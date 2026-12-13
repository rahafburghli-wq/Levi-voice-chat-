#include "VoiceChatConfig.hpp"

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <mbedtls/base64.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/sha1.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include <nlohmann/json.hpp>
#include <opus/opus.h>
#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <poll.h>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

using json = nlohmann::json;
using namespace std::chrono_literals;

constexpr char kLogTag[] = "LeviVoiceChat";
constexpr char kModuleId[] = "levi_voice_chat.groups";
constexpr char kConnectButton[] = "levi_voice_chat.connect";
constexpr char kMuteButton[] = "levi_voice_chat.mute";
constexpr char kPttButton[] = "levi_voice_chat.ptt";
constexpr int kSampleRate = 48000;
constexpr int kFrameSamples = 960; // 20 ms at 48 kHz
constexpr int kMaxOpusBytes = 1275;
constexpr std::size_t kMaxWsMessage = 16384;
constexpr std::size_t kAudioQueueLimit = 48000;

void logInfo(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  __android_log_vprint(ANDROID_LOG_INFO, kLogTag, fmt, args);
  va_end(args);
}
void logWarn(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  __android_log_vprint(ANDROID_LOG_WARN, kLogTag, fmt, args);
  va_end(args);
}
void logError(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  __android_log_vprint(ANDROID_LOG_ERROR, kLogTag, fmt, args);
  va_end(args);
}

bool validHexFingerprint(std::string_view value) {
  std::size_t count = 0;
  for (char c : value) {
    if (c == ':' || c == ' ' || c == '-') continue;
    if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    ++count;
  }
  return count == 64;
}

std::string normalizeFingerprint(std::string_view value) {
  std::string out;
  out.reserve(64);
  for (char c : value) {
    if (c == ':' || c == ' ' || c == '-') continue;
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  }
  return out;
}

std::string hexEncode(const unsigned char *data, std::size_t size) {
  constexpr char digits[] = "0123456789abcdef";
  std::string out;
  out.reserve(size * 2);
  for (std::size_t i = 0; i < size; ++i) {
    out.push_back(digits[data[i] >> 4]);
    out.push_back(digits[data[i] & 15]);
  }
  return out;
}

std::string randomBytesBase64(std::size_t bytes) {
  std::vector<unsigned char> raw(bytes);
  std::random_device rd;
  for (auto &value : raw) value = static_cast<unsigned char>(rd());
  std::vector<unsigned char> encoded(((bytes + 2) / 3) * 4 + 8);
  std::size_t olen = 0;
  if (mbedtls_base64_encode(encoded.data(), encoded.size(), &olen,
                            raw.data(), raw.size()) != 0) {
    return {};
  }
  return std::string(reinterpret_cast<char *>(encoded.data()), olen);
}

std::string websocketAccept(std::string_view key) {
  static constexpr char guid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
  const std::string input = std::string(key) + guid;
  unsigned char digest[20]{};
  if (mbedtls_sha1_ret(reinterpret_cast<const unsigned char *>(input.data()),
                       input.size(), digest) != 0) {
    return {};
  }
  unsigned char encoded[64]{};
  std::size_t olen = 0;
  if (mbedtls_base64_encode(encoded, sizeof(encoded), &olen, digest,
                            sizeof(digest)) != 0) {
    return {};
  }
  return std::string(reinterpret_cast<char *>(encoded), olen);
}

struct ServerSettings {
  std::string host;
  std::string port;
  std::string certificateSha256;
  std::string nickname;
  std::string groupName;
};

class AudioEngine {
public:
  bool start() {
    stop();
    AAudioStreamBuilder *builder = nullptr;
    aaudio_result_t result = AAudio_createStreamBuilder(&builder);
    if (result != AAUDIO_OK || builder == nullptr) {
      logError("AAudio builder creation failed: %s", AAudio_convertResultToText(result));
      return false;
    }

    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSampleRate(builder, kSampleRate);
    AAudioStreamBuilder_setChannelCount(builder, 1);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_VOICE_COMMUNICATION);
    AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_SPEECH);
    AAudioStreamBuilder_setDataCallback(builder, &AudioEngine::dataCallback, this);
    AAudioStreamBuilder_setErrorCallback(builder, &AudioEngine::errorCallback, this);
    result = AAudioStreamBuilder_openStream(builder, &mOutput);
    AAudioStreamBuilder_delete(builder);
    if (result != AAUDIO_OK || mOutput == nullptr) {
      logError("Audio output open failed: %s", AAudio_convertResultToText(result));
      stop();
      return false;
    }

    builder = nullptr;
    result = AAudio_createStreamBuilder(&builder);
    if (result != AAUDIO_OK || builder == nullptr) {
      logError("AAudio input builder creation failed: %s", AAudio_convertResultToText(result));
      stop();
      return false;
    }

    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_INPUT);
    AAudioStreamBuilder_setSampleRate(builder, kSampleRate);
    AAudioStreamBuilder_setChannelCount(builder, 1);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setInputPreset(builder, AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION);
    AAudioStreamBuilder_setDataCallback(builder, &AudioEngine::dataCallback, this);
    AAudioStreamBuilder_setErrorCallback(builder, &AudioEngine::errorCallback, this);
    result = AAudioStreamBuilder_openStream(builder, &mInput);
    AAudioStreamBuilder_delete(builder);
    if (result != AAUDIO_OK || mInput == nullptr) {
      logError("Microphone open failed (%s). Check LeviLauncher microphone permission.",
               AAudio_convertResultToText(result));
      stop();
      return false;
    }

    {
      std::lock_guard lock(mQueueMutex);
      mCapture.clear();
      mPlayback.clear();
    }

    result = AAudioStream_requestStart(mOutput);
    if (result != AAUDIO_OK) {
      logError("Audio output start failed: %s", AAudio_convertResultToText(result));
      stop();
      return false;
    }
    result = AAudioStream_requestStart(mInput);
    if (result != AAUDIO_OK) {
      logError("Microphone start failed: %s", AAudio_convertResultToText(result));
      stop();
      return false;
    }
    mRunning = true;
    logInfo("Android voice audio started (48 kHz mono, 20 ms Opus frames)");
    return true;
  }

  void stop() {
    mRunning = false;
    if (mInput) {
      AAudioStream_requestStop(mInput);
      AAudioStream_close(mInput);
      mInput = nullptr;
    }
    if (mOutput) {
      AAudioStream_requestStop(mOutput);
      AAudioStream_close(mOutput);
      mOutput = nullptr;
    }
    std::lock_guard lock(mQueueMutex);
    mCapture.clear();
    mPlayback.clear();
  }

  bool popCapture(std::array<std::int16_t, kFrameSamples> &frame) {
    std::lock_guard lock(mQueueMutex);
    if (mCapture.size() < frame.size()) return false;
    for (auto &sample : frame) {
      sample = mCapture.front();
      mCapture.pop_front();
    }
    return true;
  }

  void clearCapture() {
    std::lock_guard lock(mQueueMutex);
    mCapture.clear();
  }

  void pushPlayback(const std::int16_t *samples, std::size_t count) {
    std::lock_guard lock(mQueueMutex);
    if (mPlayback.size() + count > kAudioQueueLimit) {
      const auto excess = mPlayback.size() + count - kAudioQueueLimit;
      for (std::size_t i = 0; i < excess && !mPlayback.empty(); ++i)
        mPlayback.pop_front();
    }
    for (std::size_t i = 0; i < count; ++i) mPlayback.push_back(samples[i]);
  }

  bool running() const { return mRunning.load(); }

private:
  AAudioStream *mInput = nullptr;
  AAudioStream *mOutput = nullptr;
  std::atomic_bool mRunning{false};
  std::mutex mQueueMutex;
  std::deque<std::int16_t> mCapture;
  std::deque<std::int16_t> mPlayback;

  static aaudio_data_callback_result_t dataCallback(
      AAudioStream *, void *userData, void *audioData, std::int32_t numFrames) {
    auto *self = static_cast<AudioEngine *>(userData);
    if (!self || !audioData || numFrames <= 0) return AAUDIO_CALLBACK_RESULT_CONTINUE;

    auto *samples = static_cast<std::int16_t *>(audioData);
    std::lock_guard lock(self->mQueueMutex);
    if (!self->mRunning.load() && self->mInput != nullptr) {
      // The stream may begin callbacks just before the start flag is set.
    }
    if (self->mInput != nullptr) {
      const std::size_t count = static_cast<std::size_t>(numFrames);
      for (std::size_t i = 0; i < count; ++i) self->mCapture.push_back(samples[i]);
      while (self->mCapture.size() > kAudioQueueLimit)
        self->mCapture.pop_front();
    } else {
      auto *out = samples;
      std::fill(out, out + numFrames, 0);
      const std::size_t count = static_cast<std::size_t>(numFrames);
      const std::size_t available = std::min(count, self->mPlayback.size());
      for (std::size_t i = 0; i < available; ++i) {
        out[i] = self->mPlayback.front();
        self->mPlayback.pop_front();
      }
      if (available < count) std::fill(out + available, out + count, 0);
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
  }

  static void errorCallback(AAudioStream *, void *, aaudio_result_t error) {
    logError("AAudio stream error: %s", AAudio_convertResultToText(error));
  }
};

class SecureWebSocket {
public:
  SecureWebSocket() {
    mbedtls_net_init(&mNet);
    mbedtls_ssl_init(&mSsl);
    mbedtls_ssl_config_init(&mConfig);
    mbedtls_entropy_init(&mEntropy);
    mbedtls_ctr_drbg_init(&mDrbg);
  }

  ~SecureWebSocket() { cleanup(); }

  bool connect(const ServerSettings &settings, const std::atomic_bool &stopFlag) {
    mStop = &stopFlag;
    if (settings.host.empty() || settings.port.empty() ||
        !validHexFingerprint(settings.certificateSha256)) {
      logError("Set the voice server host, port, and 64-character TLS SHA-256 fingerprint first.");
      return false;
    }

    const std::string personalization = "Levi Voice Chat Android";
    int ret = mbedtls_ctr_drbg_seed(
        &mDrbg, mbedtls_entropy_func, &mEntropy,
        reinterpret_cast<const unsigned char *>(personalization.data()),
        personalization.size());
    if (ret != 0) return tlsError("random seed", ret);

    ret = mbedtls_net_connect(&mNet, settings.host.c_str(), settings.port.c_str(),
                              MBEDTLS_NET_PROTO_TCP);
    if (ret != 0) return tlsError("TCP connect", ret);
    ret = mbedtls_net_set_nonblock(&mNet);
    if (ret != 0) return tlsError("non-blocking socket", ret);

    ret = mbedtls_ssl_config_defaults(&mConfig, MBEDTLS_SSL_IS_CLIENT,
                                      MBEDTLS_SSL_TRANSPORT_STREAM,
                                      MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret != 0) return tlsError("TLS defaults", ret);
    mbedtls_ssl_conf_rng(&mConfig, mbedtls_ctr_drbg_random, &mDrbg);
    // The certificate is checked against an explicit SHA-256 pin immediately
    // after the handshake. No unpinned server is accepted.
    mbedtls_ssl_conf_authmode(&mConfig, MBEDTLS_SSL_VERIFY_OPTIONAL);
    ret = mbedtls_ssl_setup(&mSsl, &mConfig);
    if (ret != 0) return tlsError("TLS setup", ret);
    ret = mbedtls_ssl_set_hostname(&mSsl, settings.host.c_str());
    if (ret != 0) return tlsError("TLS hostname", ret);
    mbedtls_ssl_set_bio(&mSsl, &mNet, mbedtls_net_send, mbedtls_net_recv, nullptr);

    while (!stopFlag.load()) {
      ret = mbedtls_ssl_handshake(&mSsl);
      if (ret == 0) break;
      if (ret == MBEDTLS_ERR_SSL_WANT_READ) {
        waitSocket(POLLIN, 100);
        continue;
      }
      if (ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
        waitSocket(POLLOUT, 100);
        continue;
      }
      return tlsError("TLS handshake", ret);
    }
    if (stopFlag.load()) return false;

    const mbedtls_x509_crt *peer = mbedtls_ssl_get_peer_cert(&mSsl);
    if (!peer || !peer->raw.p || peer->raw.len == 0) {
      logError("The voice server did not present a TLS certificate.");
      return false;
    }
    unsigned char digest[32]{};
    ret = mbedtls_sha256_ret(peer->raw.p, peer->raw.len, digest, 0);
    if (ret != 0) return tlsError("certificate fingerprint", ret);
    const auto actual = hexEncode(digest, sizeof(digest));
    const auto expected = normalizeFingerprint(settings.certificateSha256);
    if (actual != expected) {
      logError("TLS certificate fingerprint mismatch. Refusing connection.");
      return false;
    }

    return websocketUpgrade(settings.host, settings.port);
  }

  bool sendText(const std::string &text) {
    return sendFrame(0x1, reinterpret_cast<const unsigned char *>(text.data()),
                     text.size());
  }

  bool sendBinary(const std::vector<unsigned char> &data) {
    return sendFrame(0x2, data.data(), data.size());
  }

  bool sendPong(const unsigned char *payload, std::size_t size) {
    return sendFrame(0xA, payload, size);
  }

  bool readAvailable(std::vector<unsigned char> &buffer) {
    if (!waitSocket(POLLIN, 5) && mbedtls_ssl_check_pending(&mSsl) == 0)
      return true;
    for (;;) {
      unsigned char data[4096];
      const int ret = mbedtls_ssl_read(&mSsl, data, sizeof(data));
      if (ret > 0) {
        buffer.insert(buffer.end(), data, data + ret);
        if (buffer.size() > 4 * kMaxWsMessage) {
          logError("Voice server sent an oversized WebSocket stream.");
          return false;
        }
        continue;
      }
      if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE)
        return true;
      if (ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || ret == 0) return false;
      if (ret == MBEDTLS_ERR_SSL_TIMEOUT) return true;
      return tlsError("TLS read", ret);
    }
  }

  struct Frame {
    unsigned char opcode = 0;
    std::vector<unsigned char> payload;
  };

  bool popFrame(std::vector<unsigned char> &buffer, Frame &frame) {
    if (buffer.size() < 2) return false;
    const unsigned char b0 = buffer[0];
    const unsigned char b1 = buffer[1];
    if ((b0 & 0x80) == 0) return false; // Fragmented messages are not emitted by our server.
    const unsigned char opcode = b0 & 0x0F;
    const bool masked = (b1 & 0x80) != 0;
    std::uint64_t length = b1 & 0x7F;
    std::size_t header = 2;
    if (length == 126) {
      if (buffer.size() < 4) return false;
      length = (static_cast<std::uint64_t>(buffer[2]) << 8) | buffer[3];
      header = 4;
    } else if (length == 127) {
      if (buffer.size() < 10) return false;
      length = 0;
      for (int i = 0; i < 8; ++i) length = (length << 8) | buffer[2 + i];
      header = 10;
    }
    if (length > kMaxWsMessage) {
      logError("Voice server frame exceeded size limit.");
      return false;
    }
    unsigned char mask[4]{};
    if (masked) {
      if (buffer.size() < header + 4) return false;
      std::copy_n(buffer.data() + header, 4, mask);
      header += 4;
    }
    if (buffer.size() < header + length) return false;
    frame.opcode = opcode;
    frame.payload.resize(static_cast<std::size_t>(length));
    for (std::size_t i = 0; i < length; ++i) {
      frame.payload[i] = buffer[header + i] ^ (masked ? mask[i & 3] : 0);
    }
    buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(header + length));
    return true;
  }

private:
  mbedtls_net_context mNet;
  mbedtls_ssl_context mSsl;
  mbedtls_ssl_config mConfig;
  mbedtls_entropy_context mEntropy;
  mbedtls_ctr_drbg_context mDrbg;
  const std::atomic_bool *mStop = nullptr;
  bool mCleaned = false;

  bool waitSocket(short events, int timeoutMs) {
    if (mNet.fd < 0) return false;
    pollfd pfd{mNet.fd, events, 0};
    const int result = ::poll(&pfd, 1, timeoutMs);
    return result > 0 && (pfd.revents & (events | POLLERR | POLLHUP)) != 0;
  }

  bool writeAll(const unsigned char *data, std::size_t size) {
    std::size_t sent = 0;
    while (sent < size && (!mStop || !mStop->load())) {
      const int ret = mbedtls_ssl_write(&mSsl, data + sent,
                                        static_cast<std::size_t>(size - sent));
      if (ret > 0) {
        sent += static_cast<std::size_t>(ret);
        continue;
      }
      if (ret == MBEDTLS_ERR_SSL_WANT_READ) {
        waitSocket(POLLIN, 100);
        continue;
      }
      if (ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
        waitSocket(POLLOUT, 100);
        continue;
      }
      return tlsError("TLS write", ret);
    }
    return sent == size;
  }

  bool readExact(unsigned char *data, std::size_t size) {
    std::size_t received = 0;
    while (received < size && (!mStop || !mStop->load())) {
      const int ret = mbedtls_ssl_read(&mSsl, data + received,
                                       static_cast<std::size_t>(size - received));
      if (ret > 0) {
        received += static_cast<std::size_t>(ret);
        continue;
      }
      if (ret == MBEDTLS_ERR_SSL_WANT_READ) {
        waitSocket(POLLIN, 100);
        continue;
      }
      if (ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
        waitSocket(POLLOUT, 100);
        continue;
      }
      if (ret == MBEDTLS_ERR_SSL_TIMEOUT) continue;
      return false;
    }
    return received == size;
  }

  bool websocketUpgrade(const std::string &host, const std::string &port) {
    const std::string key = randomBytesBase64(16);
    if (key.empty()) return false;
    const std::string request =
        "GET /voice HTTP/1.1\r\nHost: " + host + ":" + port +
        "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " +
        key + "\r\nSec-WebSocket-Version: 13\r\n\r\n";
    if (!writeAll(reinterpret_cast<const unsigned char *>(request.data()),
                  request.size())) return false;

    std::string response;
    response.reserve(1024);
    while (response.find("\r\n\r\n") == std::string::npos &&
           response.size() < 8192) {
      unsigned char ch = 0;
      if (!readExact(&ch, 1)) return false;
      response.push_back(static_cast<char>(ch));
    }
    const auto accept = websocketAccept(key);
    if (response.find(" 101 ") == std::string::npos ||
        response.find("Sec-WebSocket-Accept: " + accept) == std::string::npos) {
      logError("Voice server rejected the WebSocket upgrade.");
      return false;
    }
    return true;
  }

  bool sendFrame(unsigned char opcode, const unsigned char *payload,
                 std::size_t size) {
    if (size > kMaxWsMessage) return false;
    std::vector<unsigned char> frame;
    frame.reserve(size + 14);
    frame.push_back(static_cast<unsigned char>(0x80 | opcode));
    if (size < 126) {
      frame.push_back(static_cast<unsigned char>(0x80 | size));
    } else if (size <= 65535) {
      frame.push_back(0x80 | 126);
      frame.push_back(static_cast<unsigned char>((size >> 8) & 0xFF));
      frame.push_back(static_cast<unsigned char>(size & 0xFF));
    } else {
      return false;
    }
    unsigned char mask[4]{};
    std::random_device rd;
    for (auto &value : mask) value = static_cast<unsigned char>(rd());
    frame.insert(frame.end(), std::begin(mask), std::end(mask));
    for (std::size_t i = 0; i < size; ++i)
      frame.push_back(payload[i] ^ mask[i & 3]);
    return writeAll(frame.data(), frame.size());
  }

  bool tlsError(const char *where, int code) {
    char text[256]{};
    mbedtls_strerror(code, text, sizeof(text));
    logError("%s failed: %s (%d)", where, text, code);
    return false;
  }

  void cleanup() {
    if (mCleaned) return;
    mCleaned = true;
    mbedtls_ssl_free(&mSsl);
    mbedtls_ssl_config_free(&mConfig);
    mbedtls_ctr_drbg_free(&mDrbg);
    mbedtls_entropy_free(&mEntropy);
    mbedtls_net_free(&mNet);
  }
};

class VoiceClient {
public:
  ~VoiceClient() { stop(); }

  void start(ServerSettings settings, std::string password) {
    stop();
    if (password.size() < 8 || password.size() > 128) {
      logError("Group password must be between 8 and 128 characters.");
      return;
    }
    if (settings.groupName.empty() || settings.groupName.size() > 32 ||
        settings.nickname.empty() || settings.nickname.size() > 24 ||
        settings.host.empty()) {
      logError("Fill in the server host, nickname, group name, and group password.");
      return;
    }
    mStop = false;
    mMuted = false;
    mPtt = false;
    mThread = std::thread([this, settings = std::move(settings),
                           password = std::move(password)]() mutable {
      run(settings, password);
      mConnected = false;
      mAudio.stop();
      logInfo("Voice session ended.");
    });
  }

  void stop() {
    mStop = true;
    if (mThread.joinable() && mThread.get_id() != std::this_thread::get_id())
      mThread.join();
    mConnected = false;
    mAudio.stop();
  }

  void setMuted(bool muted) { mMuted = muted; }
  void setPtt(bool pressed) { mPtt = pressed; }
  bool connected() const { return mConnected.load(); }

private:
  std::atomic_bool mStop{false};
  std::atomic_bool mConnected{false};
  std::atomic_bool mMuted{false};
  std::atomic_bool mPtt{false};
  std::thread mThread;
  AudioEngine mAudio;

  void run(const ServerSettings &settings, const std::string &password) {
    SecureWebSocket socket;
    if (!socket.connect(settings, mStop)) return;

    json join = {
      {"type", "join"},
      {"group", settings.groupName},
      {"password", password},
      {"nickname", settings.nickname}
    };
    if (!socket.sendText(join.dump())) {
      logError("Could not send group join request.");
      return;
    }

    int opusError = OPUS_OK;
    OpusEncoder *encoder = opus_encoder_create(
        kSampleRate, 1, OPUS_APPLICATION_VOIP, &opusError);
    if (!encoder || opusError != OPUS_OK) {
      logError("Could not initialize Opus encoder: %d", opusError);
      if (encoder) opus_encoder_destroy(encoder);
      return;
    }
    opus_encoder_ctl(encoder, OPUS_SET_BITRATE(24000));
    opus_encoder_ctl(encoder, OPUS_SET_COMPLEXITY(5));
    opus_encoder_ctl(encoder, OPUS_SET_INBAND_FEC(1));

    std::unordered_map<std::string, OpusDecoder *> decoders;
    std::vector<unsigned char> rx;
    std::array<std::int16_t, kFrameSamples> captured{};
    std::array<unsigned char, kMaxOpusBytes> encoded{};
    std::array<std::int16_t, kFrameSamples> decoded{};
    std::array<std::int32_t, kFrameSamples> pendingMix{};
    auto lastSend = std::chrono::steady_clock::now();
    auto lastMix = lastSend;
    bool joined = false;
    bool audioStarted = false;

    while (!mStop.load()) {
      const auto now = std::chrono::steady_clock::now();

      if (joined && audioStarted && now - lastSend >= 20ms) {
        lastSend = now;
        if (mPtt.load() && !mMuted.load() && mAudio.popCapture(captured)) {
          const int bytes = opus_encode(encoder, captured.data(), kFrameSamples,
                                        encoded.data(), encoded.size());
          if (bytes > 0) {
            std::vector<unsigned char> packet;
            packet.reserve(static_cast<std::size_t>(bytes) + 1);
            packet.push_back(0x01);
            packet.insert(packet.end(), encoded.begin(), encoded.begin() + bytes);
            if (!socket.sendBinary(packet)) {
              logError("Voice packet send failed.");
              break;
            }
          }
        } else {
          mAudio.clearCapture();
        }
      }

      if (joined && audioStarted && now - lastMix >= 20ms) {
        lastMix = now;
        std::array<std::int16_t, kFrameSamples> mixed{};
        for (std::size_t i = 0; i < mixed.size(); ++i) {
          const auto sample = std::clamp(pendingMix[i], -32768, 32767);
          mixed[i] = static_cast<std::int16_t>(sample);
          pendingMix[i] = 0;
        }
        mAudio.pushPlayback(mixed.data(), mixed.size());
      }

      if (!socket.readAvailable(rx)) break;
      SecureWebSocket::Frame frame;
      while (socket.popFrame(rx, frame)) {
        if (frame.opcode == 0x8) {
          mStop = true;
          break;
        }
        if (frame.opcode == 0x9) {
          if (!socket.sendPong(frame.payload.data(), frame.payload.size()))
            mStop = true;
          continue;
        }
        if (frame.opcode == 0x1) {
          const std::string text(frame.payload.begin(), frame.payload.end());
          json message;
          try {
            message = json::parse(text);
          } catch (...) {
            logWarn("Ignoring malformed room-server message.");
            continue;
          }
          const std::string type = message.value("type", "");
          if (type == "joined") {
            if (!joined) {
              joined = true;
              mConnected = true;
              const int count = message.value("count", 0);
              logInfo("Joined group '%s' (%d/10 members).",
                      settings.groupName.c_str(), count);
              audioStarted = mAudio.start();
              if (!audioStarted) {
                logError("Audio could not start. Allow microphone permission for LeviLauncher in Android settings.");
                mStop = true;
              }
            }
          } else if (type == "members") {
            logInfo("Group member count: %d/10", message.value("count", 0));
          } else if (type == "error") {
            const std::string reason = message.value("message", "Voice server error");
            logError("Group join failed: %s", reason.c_str());
            mStop = true;
          }
        } else if (frame.opcode == 0x2 && frame.payload.size() > 17 &&
                   frame.payload[0] == 0x01 && joined && audioStarted) {
          const std::string sender(
              reinterpret_cast<const char *>(frame.payload.data() + 1), 16);
          auto it = decoders.find(sender);
          if (it == decoders.end()) {
            int decoderError = OPUS_OK;
            OpusDecoder *decoder = opus_decoder_create(kSampleRate, 1, &decoderError);
            if (!decoder || decoderError != OPUS_OK) {
              if (decoder) opus_decoder_destroy(decoder);
              continue;
            }
            it = decoders.emplace(sender, decoder).first;
          }
          const auto *opusData = frame.payload.data() + 17;
          const auto opusSize = static_cast<opus_int32>(frame.payload.size() - 17);
          const int samples = opus_decode(it->second, opusData, opusSize,
                                          decoded.data(), kFrameSamples, 0);
          if (samples > 0) {
            for (int i = 0; i < std::min(samples, kFrameSamples); ++i)
              pendingMix[static_cast<std::size_t>(i)] += decoded[static_cast<std::size_t>(i)];
          }
        }
      }
    }

    mStop = true;
    if (joined) socket.sendText(R"({"type":"leave"})");
    for (auto &[id, decoder] : decoders) {
      (void)id;
      opus_decoder_destroy(decoder);
    }
    opus_encoder_destroy(encoder);
    mConnected = false;
  }
};

class VoiceMod {
public:
  static VoiceMod &instance() {
    static VoiceMod mod;
    return mod;
  }

  VoiceMod() : mSelf(*ll::mod::NativeMod::current()) {}

  ll::mod::NativeMod &getSelf() const { return mSelf; }

  bool load() {
    std::lock_guard lock(mConfigMutex);
    mConfigFile.emplace();
    if (!mConfigFile->load()) {
      getSelf().getLogger().error("Levi Voice Chat could not load its config.");
      mConfigFile.reset();
      return false;
    }
    if (!mConfigFile->save()) {
      getSelf().getLogger().warn("Levi Voice Chat could not normalize its config.");
    }
    logInfo("Loaded Levi Voice Chat config.");
    return true;
  }

  bool enable() {
    const auto config = configSnapshot();
    const bool moduleRegistered =
        pl::modmenu::ModuleBuilder(kModuleId, "Levi Voice Chat")
          .modId(getSelf().getId())
          .description("Password-protected group voice chat. No proximity audio. Server rooms are capped at 10 members.")
          .defaultEnabled(true)
          .onToggle(onModuleToggle)
          .config("serverHost", "Voice Server Host", pl::modmenu::ConfigType::Text, config.serverHost)
          .config("serverPort", "Voice Server Port", pl::modmenu::ConfigType::Text, config.serverPort)
          .config("certificateSha256", "TLS Certificate SHA-256", pl::modmenu::ConfigType::Text, config.certificateSha256)
          .config("nickname", "Nickname", pl::modmenu::ConfigType::Text, config.nickname)
          .config("groupName", "Group Name", pl::modmenu::ConfigType::Text, config.groupName)
          .config("groupPassword", "Group Password (not saved by the mod)", pl::modmenu::ConfigType::Text, "")
          .onConfigChanged(onConfigChanged)
          .registerModule();

    const bool connectRegistered =
        moduleRegistered &&
        pl::modmenu::ButtonBuilder(kConnectButton, "Levi Voice Connect")
          .moduleId(kModuleId).label("VC").behavior(pl::modmenu::ButtonBehavior::Click)
          .onEvent(onButtonEvent).registerButton();

    const bool muteRegistered =
        moduleRegistered &&
        pl::modmenu::ButtonBuilder(kMuteButton, "Levi Voice Mute")
          .moduleId(kModuleId).label("M").behavior(pl::modmenu::ButtonBehavior::Toggle)
          .onEvent(onButtonEvent).registerButton();

    const bool pttRegistered =
        moduleRegistered &&
        pl::modmenu::ButtonBuilder(kPttButton, "Levi Voice Push To Talk")
          .moduleId(kModuleId).label("PTT").behavior(pl::modmenu::ButtonBehavior::Hold)
          .onEvent(onButtonEvent).registerButton();

    if (!moduleRegistered || !connectRegistered || !muteRegistered || !pttRegistered) {
      logError("Failed to register Levi Voice Chat controls.");
      unregisterUi();
      return false;
    }
    logInfo("Levi Voice Chat controls registered. Configure the server, group, and password before connecting.");
    return true;
  }

  bool disable() {
    mClient.stop();
    unregisterUi();
    return true;
  }

  bool unload() {
    mClient.stop();
    unregisterUi();
    std::lock_guard lock(mConfigMutex);
    mGroupPassword.clear();
    mConfigFile.reset();
    return true;
  }

private:
  ll::mod::NativeMod &mSelf;
  std::mutex mConfigMutex;
  std::optional<pl::config::ConfigFile<levivoice::VoiceChatConfig>> mConfigFile;
  std::string mGroupPassword;
  VoiceClient mClient;

  levivoice::VoiceChatConfig configSnapshot() {
    std::lock_guard lock(mConfigMutex);
    if (!mConfigFile) return {};
    return mConfigFile->value();
  }

  static void onModuleToggle(std::string_view id, bool enabled) {
    if (id != kModuleId) return;
    if (!enabled) instance().mClient.stop();
  }

  static void onConfigChanged(std::string_view id, std::string_view key,
                              std::string_view value) {
    if (id == kModuleId) instance().handleConfigChanged(key, value);
  }

  static void onButtonEvent(std::string_view id, pl::modmenu::ButtonEvent event,
                            float value) {
    instance().handleButtonEvent(id, event, value);
  }

  void handleConfigChanged(std::string_view key, std::string_view value) {
    std::lock_guard lock(mConfigMutex);
    if (key == "groupPassword") {
      mGroupPassword.assign(value);
      return; // Never write the group password into config.json.
    }
    if (!mConfigFile) return;
    auto &config = mConfigFile->value();
    if (key == "serverHost") config.serverHost.assign(value);
    else if (key == "serverPort") config.serverPort.assign(value);
    else if (key == "certificateSha256") config.certificateSha256.assign(value);
    else if (key == "nickname") config.nickname.assign(value);
    else if (key == "groupName") config.groupName.assign(value);
    else return;
    if (!mConfigFile->save())
      getSelf().getLogger().warn("Could not save Levi Voice Chat settings.");
  }

  void handleButtonEvent(std::string_view id, pl::modmenu::ButtonEvent event,
                         float value) {
    if (id == kConnectButton && event == pl::modmenu::ButtonEvent::Click) {
      if (mClient.connected()) {
        mClient.stop();
        logInfo("Disconnected from voice group.");
        return;
      }

      ServerSettings settings;
      std::string password;
      {
        std::lock_guard lock(mConfigMutex);
        if (!mConfigFile) return;
        const auto &config = mConfigFile->value();
        settings.host = config.serverHost;
        settings.port = config.serverPort;
        settings.certificateSha256 = config.certificateSha256;
        settings.nickname = config.nickname;
        settings.groupName = config.groupName;
        password = mGroupPassword;
      }
      mClient.start(std::move(settings), std::move(password));
    } else if (id == kMuteButton &&
               event == pl::modmenu::ButtonEvent::StateChanged) {
      mClient.setMuted(value > 0.5f);
      logInfo("Microphone %s.", value > 0.5f ? "muted" : "unmuted");
    } else if (id == kPttButton && event == pl::modmenu::ButtonEvent::Down) {
      mClient.setPtt(true);
    } else if (id == kPttButton && event == pl::modmenu::ButtonEvent::Up) {
      mClient.setPtt(false);
    }
  }

  void unregisterUi() {
    pl::modmenu::unregisterButton(kConnectButton);
    pl::modmenu::unregisterButton(kMuteButton);
    pl::modmenu::unregisterButton(kPttButton);
    pl::modmenu::unregisterModule(kModuleId);
  }
};

} // namespace

PL_REGISTER_MOD(VoiceMod, VoiceMod::instance())
