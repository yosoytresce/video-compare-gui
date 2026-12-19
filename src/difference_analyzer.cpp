#include "difference_analyzer.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <stdexcept>
#include "ffmpeg.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/display.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace difference_analyzer {
namespace {

constexpr double SAMPLE_INTERVAL = 0.2;

constexpr int AUDIO_RATE = 8000;
constexpr int AUDIO_HOP = 80;  // 10 ms
constexpr double AUDIO_FEATURE_RATE = static_cast<double>(AUDIO_RATE) / AUDIO_HOP;
constexpr double MAX_AUDIO_SECONDS = 15 * 60;

constexpr double IMAGE_FEATURE_INTERVAL = 0.1;
constexpr double MAX_IMAGE_ALIGN_SECONDS = 120;
constexpr int IMAGE_FEATURE_COLUMNS = 8;
constexpr int IMAGE_FEATURE_ROWS = 8;

constexpr int THUMBNAIL_LONG_SIDE = 160;
constexpr int THUMBNAIL_MIN_SIDE = 24;
constexpr int CELL_SIZE = 4;  // blocks are 2x2 cells and overlap by one cell

struct Cancelled {};

double median_of(std::vector<float> values) {
  const size_t middle = values.size() / 2;
  std::nth_element(values.begin(), values.begin() + middle, values.end());
  return values[middle];
}

// --------------------------------------------------------------------------
// Small pictures

struct Plane {
  std::vector<uint8_t> value;
  std::vector<uint8_t> low;   // minimum of the 3x3 neighbourhood
  std::vector<uint8_t> high;  // maximum of the 3x3 neighbourhood
};

struct Thumbnail {
  int width{0};
  int height{0};
  double time{0.0};
  Plane luma;
  Plane blue;
  Plane red;
};

void blur_3x3(std::vector<uint8_t>& pixels, const int width, const int height) {
  std::vector<uint8_t> rows(pixels.size());

  for (int y = 0; y < height; ++y) {
    const uint8_t* in = &pixels[y * width];
    uint8_t* out = &rows[y * width];
    for (int x = 0; x < width; ++x) {
      out[x] = static_cast<uint8_t>((in[std::max(x - 1, 0)] + 2 * in[x] + in[std::min(x + 1, width - 1)] + 2) / 4);
    }
  }
  for (int y = 0; y < height; ++y) {
    const uint8_t* above = &rows[std::max(y - 1, 0) * width];
    const uint8_t* current = &rows[y * width];
    const uint8_t* below = &rows[std::min(y + 1, height - 1) * width];
    uint8_t* out = &pixels[y * width];
    for (int x = 0; x < width; ++x) {
      out[x] = static_cast<uint8_t>((above[x] + 2 * current[x] + below[x] + 2) / 4);
    }
  }
}

void finish_plane(Plane& plane, const int width, const int height) {
  blur_3x3(plane.value, width, height);

  std::vector<uint8_t> row_low(plane.value.size());
  std::vector<uint8_t> row_high(plane.value.size());
  plane.low.resize(plane.value.size());
  plane.high.resize(plane.value.size());

  for (int y = 0; y < height; ++y) {
    const uint8_t* in = &plane.value[y * width];
    for (int x = 0; x < width; ++x) {
      const uint8_t a = in[std::max(x - 1, 0)];
      const uint8_t b = in[x];
      const uint8_t c = in[std::min(x + 1, width - 1)];
      row_low[y * width + x] = std::min(a, std::min(b, c));
      row_high[y * width + x] = std::max(a, std::max(b, c));
    }
  }
  for (int y = 0; y < height; ++y) {
    const int above = std::max(y - 1, 0) * width;
    const int current = y * width;
    const int below = std::min(y + 1, height - 1) * width;
    for (int x = 0; x < width; ++x) {
      plane.low[current + x] = std::min(row_low[above + x], std::min(row_low[current + x], row_low[below + x]));
      plane.high[current + x] = std::max(row_high[above + x], std::max(row_high[current + x], row_high[below + x]));
    }
  }
}

// Distance of each pixel to the range found around the same place in the other
// picture. Small shifts and softer edges cost nothing this way.
inline int pixel_distance(const Plane& a, const Plane& b, const int i) {
  const int forward = std::max(0, std::max(a.value[i] - b.high[i], b.low[i] - a.value[i]));
  const int backward = std::max(0, std::max(b.value[i] - a.high[i], a.low[i] - b.value[i]));
  return std::max(forward, backward);
}

// Difference of the most different zone of the picture, so that a small logo
// or a caption is not lost in the average of the whole picture.
float most_different_zone(const Thumbnail& a, const Thumbnail& b) {
  const int columns = a.width / CELL_SIZE;
  const int rows = a.height / CELL_SIZE;
  std::vector<int> cells(static_cast<size_t>(columns) * rows, 0);

  for (int y = 0; y < rows * CELL_SIZE; ++y) {
    for (int x = 0; x < columns * CELL_SIZE; ++x) {
      const int i = y * a.width + x;
      cells[(y / CELL_SIZE) * columns + x / CELL_SIZE] += std::max(pixel_distance(a.luma, b.luma, i), std::max(pixel_distance(a.blue, b.blue, i), pixel_distance(a.red, b.red, i)));
    }
  }

  int largest = 0;
  for (int y = 0; y + 1 < rows; ++y) {
    for (int x = 0; x + 1 < columns; ++x) {
      const int i = y * columns + x;
      largest = std::max(largest, cells[i] + cells[i + 1] + cells[i + columns] + cells[i + columns + 1]);
    }
  }
  return static_cast<float>(largest) / (4 * CELL_SIZE * CELL_SIZE);
}

double mean_luma_difference(const Thumbnail& a, const Thumbnail& b) {
  int64_t sum = 0;
  for (size_t i = 0; i < a.luma.value.size(); ++i) {
    sum += std::abs(static_cast<int>(a.luma.value[i]) - static_cast<int>(b.luma.value[i]));
  }
  return static_cast<double>(sum) / static_cast<double>(a.luma.value.size());
}

// --------------------------------------------------------------------------
// Reading files

class MediaReader {
 public:
  MediaReader(const std::string& file_name, const AVMediaType type, const std::atomic_bool& cancelled) : cancelled_(cancelled) {
    format_ = avformat_alloc_context();
    if (format_ == nullptr) {
      throw std::runtime_error("Out of memory");
    }
    format_->interrupt_callback.callback = [](void* opaque) -> int { return static_cast<const std::atomic_bool*>(opaque)->load() ? 1 : 0; };
    format_->interrupt_callback.opaque = const_cast<std::atomic_bool*>(&cancelled_);

    try {
      // Frees the context and sets it to null on failure.
      ffmpeg::check(file_name, avformat_open_input(&format_, file_name.c_str(), nullptr, nullptr));
      ffmpeg::check(file_name, avformat_find_stream_info(format_, nullptr));

      const int video_index = av_find_best_stream(format_, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
      stream_index_ = av_find_best_stream(format_, type, -1, -1, nullptr, 0);
      if (stream_index_ < 0) {
        close();
        return;
      }

      for (unsigned int i = 0; i < format_->nb_streams; ++i) {
        format_->streams[i]->discard = static_cast<int>(i) == stream_index_ ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
      }

      // Same origin as Demuxer::video_start_time(), used by the player.
      const AVStream* origin_stream = video_index >= 0 ? format_->streams[video_index] : stream();
      if (origin_stream->start_time != AV_NOPTS_VALUE) {
        origin_ = origin_stream->start_time * av_q2d(origin_stream->time_base);
      } else if (format_->start_time != AV_NOPTS_VALUE) {
        origin_ = format_->start_time * AV_TIME_TO_SEC;
      }

      const AVCodec* codec = avcodec_find_decoder(stream()->codecpar->codec_id);
      if (codec == nullptr) {
        close();
        return;
      }
      codec_ = avcodec_alloc_context3(codec);
      ffmpeg::check(file_name, avcodec_parameters_to_context(codec_, stream()->codecpar));
      codec_->pkt_timebase = stream()->time_base;
      // Leave room for the player, which decodes the same videos meanwhile.
      codec_->thread_count = std::max(1, std::min(6, static_cast<int>(std::thread::hardware_concurrency()) / 2));
      ffmpeg::check(file_name, avcodec_open2(codec_, codec, nullptr));

      packet_ = av_packet_alloc();
      frame_ = av_frame_alloc();
      if (packet_ == nullptr || frame_ == nullptr) {
        throw std::runtime_error("Out of memory");
      }
    } catch (...) {
      close();
      throw;
    }
  }

  ~MediaReader() { close(); }

  MediaReader(const MediaReader&) = delete;
  MediaReader& operator=(const MediaReader&) = delete;

  bool valid() const { return codec_ != nullptr; }
  const AVStream* stream() const { return format_->streams[stream_index_]; }
  const AVCodecContext* codec() const { return codec_; }
  AVFormatContext* format() const { return format_; }

  double duration() const {
    if (stream()->duration != AV_NOPTS_VALUE) {
      return stream()->duration * av_q2d(stream()->time_base);
    }
    return format_->duration != AV_NOPTS_VALUE ? format_->duration * AV_TIME_TO_SEC : 0.0;
  }

  // Next decoded frame, or null at the end. Owned by the reader.
  const AVFrame* next() {
    for (;;) {
      if (cancelled_) {
        throw Cancelled{};
      }

      av_frame_unref(frame_);
      const int status = avcodec_receive_frame(codec_, frame_);
      if (status >= 0) {
        return frame_;
      }
      if (status != AVERROR(EAGAIN) || draining_) {
        return nullptr;
      }

      const int read_status = av_read_frame(format_, packet_);
      if (read_status < 0) {
        if (cancelled_) {
          throw Cancelled{};
        }
        draining_ = true;
        avcodec_send_packet(codec_, nullptr);
        continue;
      }
      if (packet_->stream_index == stream_index_) {
        // Damaged packets are skipped, as the player does.
        avcodec_send_packet(codec_, packet_);
      }
      av_packet_unref(packet_);
    }
  }

  double time_of(const AVFrame* frame) const {
    const int64_t pts = frame->best_effort_timestamp != AV_NOPTS_VALUE ? frame->best_effort_timestamp : frame->pts;
    return pts == AV_NOPTS_VALUE ? std::numeric_limits<double>::lowest() : pts * av_q2d(stream()->time_base) - origin_;
  }

  static bool has_time(const double time) { return time > -1e9; }

  void seek(const double time) {
    const int64_t target = static_cast<int64_t>((std::max(time, 0.0) + origin_) / av_q2d(stream()->time_base));
    if (av_seek_frame(format_, stream_index_, target, AVSEEK_FLAG_BACKWARD) < 0) {
      av_seek_frame(format_, stream_index_, target, 0);
    }
    avcodec_flush_buffers(codec_);
    draining_ = false;
  }

 private:
  void close() {
    av_frame_free(&frame_);
    av_packet_free(&packet_);
    avcodec_free_context(&codec_);
    avformat_close_input(&format_);
  }

  const std::atomic_bool& cancelled_;
  AVFormatContext* format_{nullptr};
  AVCodecContext* codec_{nullptr};
  AVPacket* packet_{nullptr};
  AVFrame* frame_{nullptr};
  int stream_index_{-1};
  double origin_{0.0};
  bool draining_{false};
};

class VideoReader {
 public:
  VideoReader(const std::string& file_name, const std::atomic_bool& cancelled) : reader_(file_name, AVMEDIA_TYPE_VIDEO, cancelled) {
    if (!reader_.valid()) {
      throw std::runtime_error(file_name + ": no readable video stream");
    }
    quarter_turns_ = find_quarter_turns();
  }

  ~VideoReader() { sws_freeContext(scaler_); }

  VideoReader(const VideoReader&) = delete;
  VideoReader& operator=(const VideoReader&) = delete;

  double duration() const { return reader_.duration(); }

  double frame_duration() const {
    const AVRational rate = av_guess_frame_rate(reader_.format(), const_cast<AVStream*>(reader_.stream()), nullptr);
    return rate.num > 0 && rate.den > 0 ? av_q2d(av_inv_q(rate)) : 1.0 / 25.0;
  }

  double display_aspect() const {
    double aspect = static_cast<double>(reader_.codec()->width) / std::max(1, reader_.codec()->height);
    const AVRational pixel = av_guess_sample_aspect_ratio(reader_.format(), const_cast<AVStream*>(reader_.stream()), nullptr);
    if (pixel.num > 0 && pixel.den > 0) {
      aspect *= av_q2d(pixel);
    }
    return quarter_turns_ % 2 != 0 ? 1.0 / aspect : aspect;
  }

  void set_thumbnail_size(const int width, const int height) {
    width_ = width;
    height_ = height;
  }

  // Color matrix written in the file, or a negative value.
  int declared_color_matrix() const { return is_color_matrix(reader_.codec()->colorspace) ? static_cast<int>(reader_.codec()->colorspace) : -1; }
  int usual_color_matrix() const { return std::min(reader_.codec()->width, reader_.codec()->height) >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601; }
  void set_default_color_matrix(const int matrix) { default_color_matrix_ = matrix; }

  // Moves to the next frame; false at the end.
  bool advance() {
    do {
      frame_ = reader_.next();
      if (frame_ == nullptr) {
        return false;
      }
      time_ = reader_.time_of(frame_);
    } while (!MediaReader::has_time(time_));
    return true;
  }

  double time() const { return time_; }

  // Moves to the first frame that is not before "time".
  bool advance_to(const double time) {
    while (advance()) {
      if (time_ >= time) {
        return true;
      }
    }
    return false;
  }

  void seek(const double time) { reader_.seek(time); }

  std::shared_ptr<const Thumbnail> thumbnail() {
    const bool sideways = quarter_turns_ % 2 != 0;
    const int scaled_width = sideways ? height_ : width_;
    const int scaled_height = sideways ? width_ : height_;

    const AVPixelFormat format = static_cast<AVPixelFormat>(frame_->format);
    scaler_ = sws_getCachedContext(scaler_, frame_->width, frame_->height, format, scaled_width, scaled_height, AV_PIX_FMT_RGB24, SWS_AREA, nullptr, nullptr, nullptr);
    if (scaler_ == nullptr) {
      throw std::runtime_error("Unsupported picture format");
    }

    const int matrix = is_color_matrix(frame_->colorspace) ? static_cast<int>(frame_->colorspace) : default_color_matrix_;
    sws_setColorspaceDetails(scaler_, sws_getCoefficients(matrix), frame_->color_range == AVCOL_RANGE_JPEG ? 1 : 0, sws_getCoefficients(SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);

    const int stride = (scaled_width * 3 + 63) & ~63;
    rgb_.resize(static_cast<size_t>(stride) * scaled_height + 64);
    uint8_t* destination[4] = {rgb_.data(), nullptr, nullptr, nullptr};
    int strides[4] = {stride, 0, 0, 0};
    sws_scale(scaler_, frame_->data, frame_->linesize, 0, frame_->height, destination, strides);

    auto result = std::make_shared<Thumbnail>();
    result->width = width_;
    result->height = height_;
    result->time = time_;
    const size_t size = static_cast<size_t>(width_) * height_;
    result->luma.value.resize(size);
    result->blue.value.resize(size);
    result->red.value.resize(size);

    for (int y = 0; y < scaled_height; ++y) {
      const uint8_t* pixel = &rgb_[static_cast<size_t>(y) * stride];
      for (int x = 0; x < scaled_width; ++x, pixel += 3) {
        int target_x = x;
        int target_y = y;
        if (quarter_turns_ == 1) {
          target_x = width_ - 1 - y;
          target_y = x;
        } else if (quarter_turns_ == 2) {
          target_x = width_ - 1 - x;
          target_y = height_ - 1 - y;
        } else if (quarter_turns_ == 3) {
          target_x = y;
          target_y = height_ - 1 - x;
        }

        const int luma = (54 * pixel[0] + 183 * pixel[1] + 19 * pixel[2]) >> 8;
        const size_t i = static_cast<size_t>(target_y) * width_ + target_x;
        result->luma.value[i] = static_cast<uint8_t>(luma);
        result->blue.value[i] = static_cast<uint8_t>(128 + (pixel[2] - luma) / 2);
        result->red.value[i] = static_cast<uint8_t>(128 + (pixel[0] - luma) / 2);
      }
    }

    finish_plane(result->luma, width_, height_);
    finish_plane(result->blue, width_, height_);
    finish_plane(result->red, width_, height_);
    return result;
  }

 private:
  static bool is_color_matrix(const AVColorSpace color_space) { return color_space != AVCOL_SPC_UNSPECIFIED && color_space != AVCOL_SPC_RGB; }

  // Clockwise quarter turns needed to show the picture upright.
  int find_quarter_turns() const {
    const int32_t* matrix = nullptr;
#if LIBAVFORMAT_VERSION_MAJOR >= 62
    const AVCodecParameters* parameters = reader_.stream()->codecpar;
    const AVPacketSideData* side_data = av_packet_side_data_get(parameters->coded_side_data, parameters->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (side_data != nullptr && side_data->size >= 9 * sizeof(int32_t)) {
      matrix = reinterpret_cast<const int32_t*>(side_data->data);
    }
#else
    matrix = reinterpret_cast<const int32_t*>(av_stream_get_side_data(const_cast<AVStream*>(reader_.stream()), AV_PKT_DATA_DISPLAYMATRIX, nullptr));
#endif
    if (matrix == nullptr) {
      return 0;
    }
    const int turns = static_cast<int>(std::lround(-av_display_rotation_get(matrix) / 90.0));
    return ((turns % 4) + 4) % 4;
  }

  MediaReader reader_;
  const AVFrame* frame_{nullptr};
  double time_{0.0};
  int quarter_turns_{0};
  int default_color_matrix_{SWS_CS_DEFAULT};
  int width_{THUMBNAIL_LONG_SIDE};
  int height_{THUMBNAIL_LONG_SIDE};
  SwsContext* scaler_{nullptr};
  std::vector<uint8_t> rgb_;
};

void prepare_pair(VideoReader& left, VideoReader& right) {
  const double aspect = std::min(std::max(left.display_aspect(), 0.1), 10.0);
  int width = THUMBNAIL_LONG_SIDE;
  int height = THUMBNAIL_LONG_SIDE;
  if (aspect >= 1.0) {
    height = std::max(THUMBNAIL_MIN_SIDE, static_cast<int>(std::lround(THUMBNAIL_LONG_SIDE / aspect)));
  } else {
    width = std::max(THUMBNAIL_MIN_SIDE, static_cast<int>(std::lround(THUMBNAIL_LONG_SIDE * aspect)));
  }
  left.set_thumbnail_size(width, height);
  right.set_thumbnail_size(width, height);

  // Files often leave the color matrix out. A resized copy normally keeps the
  // one of its source, so both sides get the same guess.
  int matrix = left.declared_color_matrix();
  if (matrix < 0) {
    matrix = right.declared_color_matrix();
  }
  if (matrix < 0) {
    matrix = left.usual_color_matrix();
  }
  left.set_default_color_matrix(matrix);
  right.set_default_color_matrix(matrix);
}

// --------------------------------------------------------------------------
// Offset from the audio

struct AudioFeatures {
  std::vector<float> values;
  double start{0.0};
};

// How the loudness changes every 10 ms. It survives re-encoding and a different
// volume.
AudioFeatures read_audio_features(const std::string& file_name, const std::atomic_bool& cancelled) {
  AudioFeatures features;
  MediaReader reader(file_name, AVMEDIA_TYPE_AUDIO, cancelled);
  if (!reader.valid()) {
    return features;
  }

  SwrContext* raw_resampler = nullptr;
  std::unique_ptr<SwrContext*, void (*)(SwrContext**)> resampler(&raw_resampler, [](SwrContext** context) { swr_free(context); });
  int input_rate = 0;
  int input_format = -1;
  int input_channels = 0;

  std::vector<float> samples;
  std::vector<float> chunk;
  bool started = false;

  while (const AVFrame* frame = reader.next()) {
    const double time = reader.time_of(frame);
    if (!started) {
      if (!MediaReader::has_time(time)) {
        continue;
      }
      features.start = time;
      started = true;
    }

    if (raw_resampler == nullptr || frame->sample_rate != input_rate || frame->format != input_format || frame->ch_layout.nb_channels != input_channels) {
      swr_free(&raw_resampler);
      AVChannelLayout mono;
      av_channel_layout_default(&mono, 1);
      AVChannelLayout input;
      if (frame->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) {
        av_channel_layout_default(&input, frame->ch_layout.nb_channels);
      } else {
        av_channel_layout_copy(&input, &frame->ch_layout);
      }
      const int status = swr_alloc_set_opts2(&raw_resampler, &mono, AV_SAMPLE_FMT_FLT, AUDIO_RATE, &input, static_cast<AVSampleFormat>(frame->format), frame->sample_rate, 0, nullptr);
      av_channel_layout_uninit(&input);
      ffmpeg::check(status);
      ffmpeg::check(swr_init(raw_resampler));
      input_rate = frame->sample_rate;
      input_format = frame->format;
      input_channels = frame->ch_layout.nb_channels;
    }

    // Follow the time stamps when the stream has holes.
    if (MediaReader::has_time(time)) {
      const int64_t expected = std::llround((time - features.start) * AUDIO_RATE);
      const int64_t missing = expected - static_cast<int64_t>(samples.size());
      if (missing > AUDIO_RATE / 10 && expected < static_cast<int64_t>(MAX_AUDIO_SECONDS * AUDIO_RATE)) {
        samples.resize(static_cast<size_t>(expected), 0.0F);
      }
    }

    chunk.resize(static_cast<size_t>(swr_get_out_samples(raw_resampler, frame->nb_samples)) + 32);
    uint8_t* output = reinterpret_cast<uint8_t*>(chunk.data());
    const int count = swr_convert(raw_resampler, &output, static_cast<int>(chunk.size()), const_cast<const uint8_t**>(frame->extended_data), frame->nb_samples);
    if (count > 0) {
      samples.insert(samples.end(), chunk.begin(), chunk.begin() + count);
    }
    if (samples.size() >= static_cast<size_t>(MAX_AUDIO_SECONDS * AUDIO_RATE)) {
      break;
    }
  }

  const size_t count = samples.size() / AUDIO_HOP;
  std::vector<double> energy(count, 0.0);
  double mean_energy = 0.0;
  for (size_t i = 0; i < count; ++i) {
    for (int j = 0; j < AUDIO_HOP; ++j) {
      const double sample = samples[i * AUDIO_HOP + j];
      energy[i] += sample * sample;
    }
    energy[i] /= AUDIO_HOP;
    mean_energy += energy[i] / count;
  }
  if (count < 4 || mean_energy < 1e-9) {
    return features;  // silence
  }

  // The floor keeps noise in silent passages from looking like sound.
  const double floor = mean_energy * 1e-3;
  std::vector<double> loudness(count);
  for (size_t i = 0; i < count; ++i) {
    loudness[i] = std::log(energy[i] + energy[std::min(i + 1, count - 1)] + floor);
  }
  features.values.resize(count, 0.0F);
  for (size_t i = 2; i < count; ++i) {
    features.values[i] = static_cast<float>(std::max(-3.0, std::min(3.0, loudness[i] - loudness[i - 2])));
  }
  return features;
}

using Complex = std::complex<float>;

void fft(std::vector<Complex>& data, const bool inverse) {
  const size_t size = data.size();
  for (size_t i = 1, j = 0; i < size; ++i) {
    size_t bit = size >> 1;
    for (; (j & bit) != 0; bit >>= 1) {
      j ^= bit;
    }
    j ^= bit;
    if (i < j) {
      std::swap(data[i], data[j]);
    }
  }

  const double pi = std::acos(-1.0);
  for (size_t length = 2; length <= size; length <<= 1) {
    const size_t half = length / 2;
    std::vector<Complex> factors(half);
    for (size_t k = 0; k < half; ++k) {
      const double angle = (inverse ? 2.0 : -2.0) * pi * static_cast<double>(k) / static_cast<double>(length);
      factors[k] = Complex(static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)));
    }
    for (size_t i = 0; i < size; i += length) {
      for (size_t k = 0; k < half; ++k) {
        const Complex even = data[i + k];
        const Complex odd = data[i + k + half] * factors[k];
        data[i + k] = even + odd;
        data[i + k + half] = even - odd;
      }
    }
  }
}

std::vector<double> cumulative_energy(const std::vector<float>& values) {
  std::vector<double> sums(values.size() + 1, 0.0);
  for (size_t i = 0; i < values.size(); ++i) {
    sums[i + 1] = sums[i] + static_cast<double>(values[i]) * values[i];
  }
  return sums;
}

// --------------------------------------------------------------------------
// Offset from the pictures

using ThumbnailPtr = std::shared_ptr<const Thumbnail>;

struct ImageMatch {
  bool valid{false};
  bool distinct{false};  // the pictures move enough to tell offsets apart
  double offset{0.0};
  double cost{0.0};
};

// Compares the pictures of a few moments for every offset around "center".
ImageMatch match_images_around(VideoReader& left, VideoReader& right, const double center, const double radius) {
  constexpr int MOMENTS = 5;
  constexpr double MOMENT_LENGTH = 0.8;
  constexpr double STEP = 0.004;

  ImageMatch match;
  const double begin = std::max(0.0, -center);
  const double end = std::min(left.duration(), right.duration() - center) - MOMENT_LENGTH;
  if (end <= begin) {
    return match;
  }

  const int steps = static_cast<int>(std::lround(radius / STEP));
  std::vector<double> costs(static_cast<size_t>(2 * steps + 1), 0.0);
  int samples = 0;

  for (int moment = 0; moment < MOMENTS; ++moment) {
    const double time = begin + (end - begin) * (moment + 0.5) / MOMENTS;

    std::vector<ThumbnailPtr> left_pictures;
    left.seek(time);
    for (bool more = left.advance_to(time); more && left.time() < time + MOMENT_LENGTH; more = left.advance()) {
      left_pictures.push_back(left.thumbnail());
    }

    std::vector<ThumbnailPtr> right_pictures;
    const double right_begin = time + center - radius - 0.1;
    right.seek(right_begin);
    for (bool more = right.advance_to(right_begin); more && right.time() < time + MOMENT_LENGTH + center + radius + 0.1; more = right.advance()) {
      right_pictures.push_back(right.thumbnail());
    }
    if (left_pictures.empty() || right_pictures.empty()) {
      continue;
    }

    std::vector<std::vector<double>> differences(left_pictures.size(), std::vector<double>(right_pictures.size(), -1.0));
    for (size_t i = 0; i < left_pictures.size(); ++i) {
      size_t nearest = 0;
      for (int step = -steps; step <= steps; ++step) {
        const double wanted = left_pictures[i]->time + center + step * STEP;
        while (nearest + 1 < right_pictures.size() && std::abs(right_pictures[nearest + 1]->time - wanted) < std::abs(right_pictures[nearest]->time - wanted)) {
          ++nearest;
        }
        double& difference = differences[i][nearest];
        if (difference < 0.0) {
          difference = mean_luma_difference(*left_pictures[i], *right_pictures[nearest]);
        }
        costs[static_cast<size_t>(step + steps)] += difference;
      }
      ++samples;
    }
  }
  if (samples == 0) {
    return match;
  }
  for (double& cost : costs) {
    cost /= samples;
  }

  const size_t best = static_cast<size_t>(std::min_element(costs.begin(), costs.end()) - costs.begin());
  const double worst = *std::max_element(costs.begin(), costs.end());
  const double limit = costs[best] + std::max(0.01, (worst - costs[best]) * 0.05);
  size_t first = best;
  size_t last = best;
  while (first > 0 && costs[first - 1] <= limit) {
    --first;
  }
  while (last + 1 < costs.size() && costs[last + 1] <= limit) {
    ++last;
  }

  match.valid = true;
  match.cost = costs[best];
  match.distinct = first > 0 && last + 1 < costs.size() && worst - costs[best] > 0.15;
  match.offset = match.distinct ? center + ((static_cast<double>(first) + static_cast<double>(last)) / 2.0 - steps) * STEP : center;
  return match;
}

using ImageFeature = std::vector<float>;

std::vector<ImageFeature> read_image_features(VideoReader& video) {
  std::vector<ImageFeature> features;
  ImageFeature current;
  video.seek(0.0);

  while (video.advance() && video.time() < MAX_IMAGE_ALIGN_SECONDS) {
    if (video.time() < static_cast<double>(features.size()) * IMAGE_FEATURE_INTERVAL - 1e-3) {
      continue;
    }
    const ThumbnailPtr picture = video.thumbnail();
    current.assign(IMAGE_FEATURE_COLUMNS * IMAGE_FEATURE_ROWS, 0.0F);
    std::vector<int> counts(current.size(), 0);
    for (int y = 0; y < picture->height; ++y) {
      for (int x = 0; x < picture->width; ++x) {
        const size_t cell = static_cast<size_t>(y * IMAGE_FEATURE_ROWS / picture->height) * IMAGE_FEATURE_COLUMNS + static_cast<size_t>(x * IMAGE_FEATURE_COLUMNS / picture->width);
        current[cell] += picture->luma.value[static_cast<size_t>(y) * picture->width + x];
        ++counts[cell];
      }
    }
    for (size_t i = 0; i < current.size(); ++i) {
      current[i] /= static_cast<float>(std::max(1, counts[i]));
    }
    // Low frame rates and holes repeat the picture.
    while (static_cast<double>(features.size()) * IMAGE_FEATURE_INTERVAL - 1e-3 <= video.time()) {
      features.push_back(current);
    }
  }
  return features;
}

OffsetEstimate estimate_offset_from_images(VideoReader& left, VideoReader& right, const std::atomic_bool& cancelled) {
  OffsetEstimate estimate;
  const std::vector<ImageFeature> a = read_image_features(left);
  const std::vector<ImageFeature> b = read_image_features(right);
  const int shortest = static_cast<int>(std::min(a.size(), b.size()));
  const int min_overlap = std::max(static_cast<int>(3.0 / IMAGE_FEATURE_INTERVAL), shortest * 3 / 10);
  if (shortest < min_overlap) {
    return estimate;
  }

  const int first_lag = min_overlap - static_cast<int>(a.size());
  const int last_lag = static_cast<int>(b.size()) - min_overlap;
  std::vector<float> costs;
  for (int lag = first_lag; lag <= last_lag; ++lag) {
    if (cancelled) {
      throw Cancelled{};
    }
    const int begin = std::max(0, -lag);
    const int end = std::min(static_cast<int>(a.size()), static_cast<int>(b.size()) - lag);
    double sum = 0.0;
    for (int i = begin; i < end; ++i) {
      const ImageFeature& x = a[static_cast<size_t>(i)];
      const ImageFeature& y = b[static_cast<size_t>(i + lag)];
      float difference = 0.0F;
      for (size_t k = 0; k < x.size(); ++k) {
        difference += std::abs(x[k] - y[k]);
      }
      sum += difference;
    }
    costs.push_back(static_cast<float>(sum / (static_cast<double>(end - begin) * IMAGE_FEATURE_COLUMNS * IMAGE_FEATURE_ROWS)));
  }

  const int best = static_cast<int>(std::min_element(costs.begin(), costs.end()) - costs.begin());
  const int zero = -first_lag;
  const double usual = median_of(costs);

  // Nothing to gain from moving the videos.
  if (zero >= 0 && zero < static_cast<int>(costs.size()) && costs[static_cast<size_t>(zero)] <= costs[static_cast<size_t>(best)] * 1.25 + 0.3) {
    estimate.found = costs[static_cast<size_t>(zero)] < usual * 0.5;
    return estimate;
  }

  // Slow pictures also match quite well a moment earlier or later; only a
  // separate match somewhere else makes the answer doubtful.
  int first = best;
  int last = best;
  while (first > 0 && costs[static_cast<size_t>(first - 1)] >= costs[static_cast<size_t>(first)]) {
    --first;
  }
  while (last + 1 < static_cast<int>(costs.size()) && costs[static_cast<size_t>(last + 1)] >= costs[static_cast<size_t>(last)]) {
    ++last;
  }

  double second = std::numeric_limits<double>::max();
  for (int i = 0; i < static_cast<int>(costs.size()); ++i) {
    if (i < std::min(first, best - 5) || i > std::max(last, best + 5)) {
      second = std::min(second, static_cast<double>(costs[static_cast<size_t>(i)]));
    }
  }
  estimate.score = costs[static_cast<size_t>(best)];
  estimate.found = estimate.score < usual * 0.5 && estimate.score < second * 0.7;
  estimate.offset = estimate.found ? (best + first_lag) * IMAGE_FEATURE_INTERVAL : 0.0;
  return estimate;
}

// --------------------------------------------------------------------------

Alignment find_alignment(const std::string& left_file, const std::string& right_file, const std::atomic_bool& cancelled) {
  Alignment alignment;

  OffsetEstimate audio;
  try {
    const AudioFeatures left_audio = read_audio_features(left_file, cancelled);
    const AudioFeatures right_audio = read_audio_features(right_file, cancelled);
    audio = estimate_offset(left_audio.values, right_audio.values, AUDIO_FEATURE_RATE);
    audio.offset += audio.found ? right_audio.start - left_audio.start : 0.0;
  } catch (const std::exception&) {
    // Unreadable audio: the pictures decide.
    audio = OffsetEstimate{};
  }

  VideoReader left(left_file, cancelled);
  VideoReader right(right_file, cancelled);
  prepare_pair(left, right);

  constexpr double REFINE_RADIUS = 0.2;
  ImageMatch match;

  if (audio.found) {
    alignment.method = AlignmentMethod::Audio;
    match = match_images_around(left, right, audio.offset, REFINE_RADIUS);

    // The audio of a copy may have been moved on its own; what counts here is
    // the picture.
    if (std::abs(audio.offset) > REFINE_RADIUS) {
      const ImageMatch unmoved = match_images_around(left, right, 0.0, REFINE_RADIUS);
      if (unmoved.valid && unmoved.distinct && (!match.valid || unmoved.cost < match.cost * 0.6)) {
        match = unmoved;
        alignment.method = AlignmentMethod::Image;
      }
    }
    alignment.found = true;
    alignment.offset = match.valid ? match.offset : audio.offset;
  } else {
    const OffsetEstimate image = estimate_offset_from_images(left, right, cancelled);
    if (!image.found) {
      return alignment;
    }
    alignment.method = AlignmentMethod::Image;
    alignment.found = true;
    match = match_images_around(left, right, image.offset, REFINE_RADIUS);
    alignment.offset = match.valid ? match.offset : image.offset;
  }

  // Less than a frame cannot be seen and is not worth a jump. Different frame
  // rates never match exactly, so a whole frame is allowed there.
  const double shortest_frame = std::min(left.frame_duration(), right.frame_duration());
  const double longest_frame = std::max(left.frame_duration(), right.frame_duration());
  if (std::abs(alignment.offset) < (longest_frame > shortest_frame * 1.05 ? 1.25 * longest_frame : 0.6 * shortest_frame)) {
    alignment.offset = 0.0;
  }
  return alignment;
}

}  // namespace

OffsetEstimate estimate_offset(const std::vector<float>& left, const std::vector<float>& right, const double rate) {
  OffsetEstimate estimate;
  const size_t shortest = std::min(left.size(), right.size());
  const int64_t min_overlap = std::max(static_cast<int64_t>(2.0 * rate), static_cast<int64_t>(shortest / 4));
  if (static_cast<int64_t>(shortest) < min_overlap) {
    return estimate;
  }

  size_t size = 1;
  while (size < left.size() + right.size()) {
    size <<= 1;
  }
  std::vector<Complex> a(size);
  std::vector<Complex> b(size);
  std::copy(left.begin(), left.end(), a.begin());
  std::copy(right.begin(), right.end(), b.begin());
  fft(a, false);
  fft(b, false);
  for (size_t i = 0; i < size; ++i) {
    a[i] = std::conj(a[i]) * b[i];
  }
  fft(a, true);

  const std::vector<double> left_energy = cumulative_energy(left);
  const std::vector<double> right_energy = cumulative_energy(right);

  const int64_t left_size = static_cast<int64_t>(left.size());
  const int64_t right_size = static_cast<int64_t>(right.size());
  const int64_t first_lag = min_overlap - left_size;
  const int64_t last_lag = right_size - min_overlap;

  // Correlation and its significance: a short overlap matches by chance more
  // easily than a long one.
  std::vector<float> correlation(static_cast<size_t>(last_lag - first_lag + 1), 0.0F);
  std::vector<float> significance(correlation.size(), 0.0F);
  for (int64_t lag = first_lag; lag <= last_lag; ++lag) {
    const int64_t begin = std::max<int64_t>(0, -lag);
    const int64_t end = std::min(left_size, right_size - lag);
    const double energy_a = left_energy[end] - left_energy[begin];
    const double energy_b = right_energy[end + lag] - right_energy[begin + lag];
    if (energy_a < 1e-3 || energy_b < 1e-3) {
      continue;
    }
    const size_t position = static_cast<size_t>(lag >= 0 ? lag : lag + static_cast<int64_t>(size));
    const double value = a[position].real() / static_cast<double>(size) / std::sqrt(energy_a * energy_b);
    correlation[static_cast<size_t>(lag - first_lag)] = static_cast<float>(value);
    significance[static_cast<size_t>(lag - first_lag)] = static_cast<float>(value * std::sqrt(static_cast<double>(end - begin)));
  }

  const int64_t best = std::max_element(significance.begin(), significance.end()) - significance.begin();
  const int64_t neighbourhood = static_cast<int64_t>(0.15 * rate);
  float second = 0.0F;
  for (int64_t i = 0; i < static_cast<int64_t>(significance.size()); ++i) {
    if (std::abs(i - best) > neighbourhood) {
      second = std::max(second, significance[static_cast<size_t>(i)]);
    }
  }

  constexpr float MIN_CORRELATION = 0.3F;
  constexpr float MIN_SIGNIFICANCE = 6.0F;
  constexpr float MAX_SECOND = 0.8F;  // repetitive sound has several equally good answers

  const float peak = significance[static_cast<size_t>(best)];
  estimate.score = correlation[static_cast<size_t>(best)];
  estimate.found = estimate.score >= MIN_CORRELATION && peak >= MIN_SIGNIFICANCE && second <= peak * MAX_SECOND;
  if (!estimate.found) {
    return estimate;
  }

  double fraction = 0.0;
  if (best > 0 && best + 1 < static_cast<int64_t>(correlation.size())) {
    const double before = correlation[static_cast<size_t>(best - 1)];
    const double middle = correlation[static_cast<size_t>(best)];
    const double after = correlation[static_cast<size_t>(best + 1)];
    const double curvature = before - 2.0 * middle + after;
    if (curvature < -1e-9) {
      fraction = std::max(-0.5, std::min(0.5, 0.5 * (before - after) / curvature));
    }
  }
  estimate.offset = (static_cast<double>(best + first_lag) + fraction) / rate;
  return estimate;
}

std::vector<Range> find_ranges(const std::vector<double>& times, const std::vector<float>& scores, const double sample_interval, const Sensitivity sensitivity) {
  std::vector<Range> ranges;
  if (times.empty() || times.size() != scores.size()) {
    return ranges;
  }

  // Differences below "lowest" are never reported and those above "highest"
  // always are, even when they last for the whole video.
  double lowest = 14.0;
  double highest = 45.0;
  double spread_factor = 6.0;
  if (sensitivity == Sensitivity::Low) {
    lowest = 26.0;
    highest = 70.0;
    spread_factor = 9.0;
  } else if (sensitivity == Sensitivity::High) {
    lowest = 8.0;
    highest = 28.0;
    spread_factor = 4.0;
  }

  const double usual = median_of(scores);
  std::vector<float> deviations(scores.size());
  std::transform(scores.begin(), scores.end(), deviations.begin(), [usual](const float score) { return static_cast<float>(std::abs(score - usual)); });
  const double spread = 1.4826 * median_of(deviations);
  const double threshold = std::min(highest, std::max(lowest, usual * 1.5 + spread_factor * spread));

  constexpr double MAX_GAP = 1.0;
  const size_t count = scores.size();

  for (size_t i = 0; i < count; ++i) {
    if (scores[i] <= threshold) {
      continue;
    }
    // A lone sample has to be clear, the rest need a neighbour.
    const bool supported = (i > 0 && scores[i - 1] > threshold) || (i + 1 < count && scores[i + 1] > threshold);
    if (!supported && scores[i] <= threshold * 1.5) {
      continue;
    }

    const double start = std::max(0.0, times[i] - sample_interval / 2);
    const double end = times[i] + sample_interval / 2;
    if (!ranges.empty() && start - ranges.back().end <= MAX_GAP) {
      ranges.back().end = end;
    } else {
      ranges.push_back(Range{start, end});
    }
  }
  return ranges;
}

Analyzer::Analyzer(std::string left_file, std::string right_file, const bool find_offset, const double offset)
    : left_file_(std::move(left_file)), right_file_(std::move(right_file)), find_offset_(find_offset), initial_offset_(offset), thread_([this]() { run(); }) {}

Analyzer::~Analyzer() {
  cancelled_ = true;
  wait();
}

void Analyzer::wait() {
  if (thread_.joinable()) {
    thread_.join();
  }
}

Snapshot Analyzer::snapshot() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return state_;
}

std::vector<Range> Analyzer::ranges(const Sensitivity sensitivity) const {
  std::vector<double> times;
  std::vector<float> scores;
  copy_samples(times, scores);
  return find_ranges(times, scores, SAMPLE_INTERVAL, sensitivity);
}

void Analyzer::copy_samples(std::vector<double>& times, std::vector<float>& scores) const {
  std::lock_guard<std::mutex> lock(mutex_);
  times = times_;
  scores = scores_;
}

bool Analyzer::consume_alignment(Alignment& alignment) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!alignment_pending_) {
    return false;
  }
  alignment_pending_ = false;
  alignment = alignment_;
  return true;
}

void Analyzer::run() {
  try {
    double offset = initial_offset_;

    if (find_offset_) {
      const Alignment alignment = find_alignment(left_file_, right_file_, cancelled_);
      offset = alignment.offset;
      std::lock_guard<std::mutex> lock(mutex_);
      alignment_ = alignment;
      alignment_pending_ = true;
    }

    VideoReader left(left_file_, cancelled_);
    VideoReader right(right_file_, cancelled_);
    prepare_pair(left, right);

    const double begin = std::max(0.0, -offset);
    const double end = std::min(left.duration(), right.duration() - offset);

    {
      std::lock_guard<std::mutex> lock(mutex_);
      state_.phase = Phase::Comparing;
    }

    // The same moment is rarely in both files with the same time stamp, so the
    // picture is compared with its neighbours and the closest match counts.
    const double window = 1.1 * std::max(left.frame_duration(), right.frame_duration()) + 0.01;

    if (offset > 1.0) {
      right.seek(offset - window);
    } else if (offset < -1.0) {
      left.seek(begin);
    }

    std::deque<ThumbnailPtr> candidates;
    bool right_available = right.advance();
    double next_time = begin;

    while (left.advance()) {
      if (left.time() < next_time - 1e-3) {
        continue;
      }
      const ThumbnailPtr picture = left.thumbnail();
      const double wanted = picture->time + offset;

      while (!candidates.empty() && candidates.front()->time < wanted - window) {
        candidates.pop_front();
      }
      while (right_available && right.time() <= wanted + window) {
        if (right.time() >= wanted - window) {
          candidates.push_back(right.thumbnail());
        }
        right_available = right.advance();
      }
      if (candidates.empty()) {
        if (!right_available) {
          break;
        }
        next_time = picture->time + SAMPLE_INTERVAL;
        continue;
      }

      float score = std::numeric_limits<float>::max();
      for (const ThumbnailPtr& candidate : candidates) {
        score = std::min(score, most_different_zone(*picture, *candidate));
      }

      {
        std::lock_guard<std::mutex> lock(mutex_);
        times_.push_back(picture->time);
        scores_.push_back(score);
        state_.sample_count = scores_.size();
        if (end > begin) {
          state_.progress = static_cast<float>(std::max(0.0, std::min(1.0, (picture->time - begin) / (end - begin))));
        }
      }
      next_time = std::max(next_time + SAMPLE_INTERVAL, picture->time + SAMPLE_INTERVAL / 2);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    state_.progress = 1.0F;
    state_.phase = Phase::Finished;
  } catch (const Cancelled&) {
  } catch (const std::exception& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.phase = Phase::Failed;
    state_.error = error.what();
  }
}

}  // namespace difference_analyzer
