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
#include <opus.h>
#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>
#include <pl/Input.hpp>
#include <pl/ModMenuConfig.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <iterator>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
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
constexpr char kSettingsModuleId[] = "levi_voice_chat.settings";
constexpr char kOpenMenuButton[] = "levi_voice_chat.open_menu";
constexpr char kMembersButton[] = "levi_voice_chat.members";
constexpr char kMuteButton[] = "levi_voice_chat.mute";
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

enum class MicPermissionResult {
  Granted,
  Requested,
  Denied,
  Unavailable
};

// Request RECORD_AUDIO from the currently running Minecraft Activity. Android
// displays its native permission dialog without closing the game.
MicPermissionResult checkOrRequestMicrophonePermission(JavaVM *vm, bool request) {
  if (!vm) return MicPermissionResult::Unavailable;

  JNIEnv *env = nullptr;
  bool attached = false;
  const jint vmStatus = vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6);
  if (vmStatus == JNI_EDETACHED) {
#if defined(__ANDROID__)
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return MicPermissionResult::Unavailable;
#else
    if (vm->AttachCurrentThread(reinterpret_cast<void **>(&env), nullptr) != JNI_OK)
      return MicPermissionResult::Unavailable;
#endif
    attached = true;
  } else if (vmStatus != JNI_OK) {
    return MicPermissionResult::Unavailable;
  }

  MicPermissionResult result = MicPermissionResult::Unavailable;
  jclass stateClass = env->FindClass("org/levimc/launcher/core/minecraft/MinecraftActivityState");
  jobject activity = nullptr;
  jclass activityClass = nullptr;
  jclass stringClass = nullptr;
  jstring permission = nullptr;
  jobjectArray permissions = nullptr;

  if (stateClass && !env->ExceptionCheck()) {
    const jmethodID getActivity = env->GetStaticMethodID(
        stateClass, "getCurrentActivity", "()Landroid/app/Activity;");
    if (getActivity && !env->ExceptionCheck()) {
      activity = env->CallStaticObjectMethod(stateClass, getActivity);
      if (env->ExceptionCheck()) {
        env->ExceptionClear();
        activity = nullptr;
      }
    }
  }

  if (activity) {
    activityClass = env->GetObjectClass(activity);
    const jmethodID checkPermission = activityClass
        ? env->GetMethodID(activityClass, "checkSelfPermission", "(Ljava/lang/String;)I")
        : nullptr;
    permission = env->NewStringUTF("android.permission.RECORD_AUDIO");
    if (checkPermission && permission && !env->ExceptionCheck()) {
      const jint granted = env->CallIntMethod(activity, checkPermission, permission);
      if (!env->ExceptionCheck()) {
        if (granted == 0) {
          result = MicPermissionResult::Granted;
        } else if (!request) {
          result = MicPermissionResult::Denied;
        } else {
          const jmethodID requestPermissions = env->GetMethodID(
              activityClass, "requestPermissions", "([Ljava/lang/String;I)V");
          stringClass = env->FindClass("java/lang/String");
          if (requestPermissions && stringClass && !env->ExceptionCheck()) {
            permissions = env->NewObjectArray(1, stringClass, permission);
            if (permissions && !env->ExceptionCheck()) {
              env->CallVoidMethod(activity, requestPermissions, permissions, 0x4C56);
              if (!env->ExceptionCheck()) result = MicPermissionResult::Requested;
            }
          }
        }
      }
    }
  }

  if (env->ExceptionCheck()) env->ExceptionClear();
  if (permissions) env->DeleteLocalRef(permissions);
  if (permission) env->DeleteLocalRef(permission);
  if (stringClass) env->DeleteLocalRef(stringClass);
  if (activityClass) env->DeleteLocalRef(activityClass);
  if (activity) env->DeleteLocalRef(activity);
  if (stateClass) env->DeleteLocalRef(stateClass);
  if (attached) vm->DetachCurrentThread();
  return result;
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
  if (mbedtls_sha1(reinterpret_cast<const unsigned char *>(input.data()),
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
      AAudioStream *stream, void *userData, void *audioData, std::int32_t numFrames) {
    auto *self = static_cast<AudioEngine *>(userData);
    if (!self || !audioData || numFrames <= 0) return AAUDIO_CALLBACK_RESULT_CONTINUE;

    auto *samples = static_cast<std::int16_t *>(audioData);
    std::lock_guard lock(self->mQueueMutex);
    const std::size_t count = static_cast<std::size_t>(numFrames);
    if (stream == self->mInput) {
      for (std::size_t i = 0; i < count; ++i) self->mCapture.push_back(samples[i]);
      while (self->mCapture.size() > kAudioQueueLimit)
        self->mCapture.pop_front();
    } else {
      const std::size_t available = std::min(count, self->mPlayback.size());
      for (std::size_t i = 0; i < available; ++i) {
        samples[i] = self->mPlayback.front();
        self->mPlayback.pop_front();
      }
      if (available < count) std::fill(samples + available, samples + count, 0);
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
    ret = mbedtls_sha256(peer->raw.p, peer->raw.len, digest, 0);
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

enum class GroupStatusLevel { Info, Success, Error };

struct VoiceMember { std::string nickname; bool muted = false; };

class VoiceClient {
public:
  ~VoiceClient() { stop(); }

  void setRosterChangedCallback(std::function<void()> callback) {
    std::lock_guard lock(mMembersMutex);
    mRosterChanged = std::move(callback);
  }
  void setStatusChangedCallback(
      std::function<void(std::string, std::string, GroupStatusLevel)> callback) {
    std::lock_guard lock(mStatusMutex);
    mStatusChanged = std::move(callback);
  }
  std::vector<VoiceMember> membersSnapshot() const {
    std::lock_guard lock(mMembersMutex);
    return mMembers;
  }

  bool active() const { return mConnected.load() || mAttempting.load(); }

  bool start(ServerSettings settings, std::string password, std::string action) {
    stop();
    if ((!password.empty() && password.size() < 8) || password.size() > 128) {
      logError("Leave the password blank for a public group, or use 8–128 characters.");
      publishStatus("PASSWORD NOT VALID",
                    "Leave it blank for a public group, or use 8–128 characters.",
                    GroupStatusLevel::Error);
      return false;
    }
    if (settings.groupName.empty() || settings.groupName.size() > 32 ||
        settings.nickname.empty() || settings.nickname.size() > 24) {
      logError("Fill in the group name and nickname.");
      publishStatus("GROUP DETAILS MISSING",
                    "Enter a group name and your nickname before continuing.",
                    GroupStatusLevel::Error);
      return false;
    }
    if (settings.host.empty() || settings.port.empty() ||
        !validHexFingerprint(settings.certificateSha256)) {
      logError("Set the relay host, port, and 64-character TLS SHA-256 fingerprint first.");
      publishStatus("SERVER DETAILS MISSING",
                    "Open Server and enter the relay host, TLS port and certificate fingerprint.",
                    GroupStatusLevel::Error);
      return false;
    }
    if (action != "create" && action != "join") {
      logError("Unknown group action.");
      publishStatus("UNKNOWN GROUP ACTION", "Please try Create Group or Join Group again.",
                    GroupStatusLevel::Error);
      return false;
    }
    mStop = false;
    mAttempting = true;
    publishStatus(action == "create" ? "CREATING GROUP..." : "JOINING GROUP...",
                  "Connecting to the voice relay and waiting for confirmation.",
                  GroupStatusLevel::Info);
    mThread = std::thread([this, settings = std::move(settings),
                           password = std::move(password),
                           action = std::move(action)]() mutable {
      run(settings, password, action);
      mConnected = false;
      mAttempting = false;
      mAudio.stop();
      clearMembers();
      logInfo("Voice session ended.");
    });
    return true;
  }

  void stop() {
    mStop = true;
    if (mThread.joinable() && mThread.get_id() != std::this_thread::get_id())
      mThread.join();
    mConnected = false;
    mAttempting = false;
    mAudio.stop();
    clearMembers();
  }

  void setMuted(bool muted) { mMuted = muted; }
  bool connected() const { return mConnected.load(); }

private:
  std::atomic_bool mStop{false};
  std::atomic_bool mConnected{false};
  std::atomic_bool mAttempting{false};
  std::atomic_bool mMuted{false};
  std::thread mThread;
  AudioEngine mAudio;
  mutable std::mutex mMembersMutex;
  std::vector<VoiceMember> mMembers;
  std::function<void()> mRosterChanged;
  std::mutex mStatusMutex;
  std::function<void(std::string, std::string, GroupStatusLevel)> mStatusChanged;

  void publishStatus(std::string title, std::string detail, GroupStatusLevel level) {
    std::function<void(std::string, std::string, GroupStatusLevel)> callback;
    {
      std::lock_guard lock(mStatusMutex);
      callback = mStatusChanged;
    }
    if (callback) callback(std::move(title), std::move(detail), level);
  }

  void updateMembers(const json &message) {
    std::vector<VoiceMember> next;
    if (message.contains("members") && message["members"].is_array()) {
      for (const auto &entry : message["members"]) {
        VoiceMember member;
        if (entry.is_object()) {
          member.nickname = entry.value("nickname", std::string{});
          member.muted = entry.value("muted", false);
        } else if (entry.is_string()) member.nickname = entry.get<std::string>();
        if (!member.nickname.empty()) next.push_back(std::move(member));
      }
    }
    std::function<void()> callback;
    {
      std::lock_guard lock(mMembersMutex);
      mMembers = std::move(next);
      callback = mRosterChanged;
    }
    if (callback) callback();
  }

  void clearMembers() {
    std::function<void()> callback;
    bool changed = false;
    {
      std::lock_guard lock(mMembersMutex);
      changed = !mMembers.empty();
      mMembers.clear();
      callback = mRosterChanged;
    }
    if (changed && callback) callback();
  }

  void run(const ServerSettings &settings, const std::string &password,
           const std::string &action) {
    SecureWebSocket socket;
    if (!socket.connect(settings, mStop)) {
      if (!mStop.load())
        publishStatus("CONNECTION FAILED",
                      "Check the Server tab's host, port and certificate fingerprint.",
                      GroupStatusLevel::Error);
      return;
    }

    json join = {
      {"type", "join"},
      {"action", action},
      {"group", settings.groupName},
      {"password", password},
      {"nickname", settings.nickname}
    };
    if (!socket.sendText(join.dump())) {
      logError("Could not send group join request.");
      publishStatus("GROUP REQUEST FAILED",
                    "The relay did not receive your request. Please try again.",
                    GroupStatusLevel::Error);
      return;
    }

    int opusError = OPUS_OK;
    OpusEncoder *encoder = opus_encoder_create(
        kSampleRate, 1, OPUS_APPLICATION_VOIP, &opusError);
    if (!encoder || opusError != OPUS_OK) {
      logError("Could not initialize Opus encoder: %d", opusError);
      publishStatus("VOICE AUDIO COULD NOT START",
                    "The relay accepted the request, but voice audio could not initialize.",
                    GroupStatusLevel::Error);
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
    std::optional<bool> lastAnnouncedMute;

    while (!mStop.load()) {
      const auto now = std::chrono::steady_clock::now();

      if (joined && audioStarted && now - lastSend >= 20ms) {
        lastSend = now;
        if (mMuted.load()) {
          mAudio.clearCapture();
        } else if (mAudio.popCapture(captured)) {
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
        }
      }

      if (joined && audioStarted) {
        const bool muted = mMuted.load();
        if (!lastAnnouncedMute || *lastAnnouncedMute != muted) {
          const json state = {{"type", "member_state"}, {"muted", muted}};
          if (!socket.sendText(state.dump())) { logError("Could not update microphone mute status."); break; }
          lastAnnouncedMute = muted;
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
              publishStatus("GROUP CALL ACTIVE",
                             "You are now in the live call for \"" + settings.groupName +
                                 "\". Use MUTE to silence your microphone.",
                             GroupStatusLevel::Success);
              updateMembers(message);
              audioStarted = mAudio.start();
              if (!audioStarted) {
                logError("Audio could not start. Allow microphone permission for LeviLauncher in Android settings.");
                publishStatus("GROUP READY, AUDIO NOT READY",
                              "The group exists, but voice audio could not start. Check microphone permission.",
                              GroupStatusLevel::Error);
                mStop = true;
              }
            }
          } else if (type == "members") {
            logInfo("Group member count: %d/10", message.value("count", 0));
            updateMembers(message);
          } else if (type == "error") {
            const std::string reason = message.value("message", "Voice server error");
            logError("Group join failed: %s", reason.c_str());
            publishStatus(action == "create" ? "COULD NOT CREATE GROUP" : "COULD NOT JOIN GROUP",
                          reason, GroupStatusLevel::Error);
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

    if (!mStop.load()) {
      publishStatus(joined ? "DISCONNECTED FROM GROUP" : "CONNECTION ENDED",
                    joined
                      ? "The relay connection closed. Try joining the group again."
                      : "The server did not confirm the group request. Check Server settings.",
                    GroupStatusLevel::Error);
    }
    mStop = true;
    if (joined) socket.sendText(R"({"type":"leave"})");
    clearMembers();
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

    auto &config = mConfigFile->value();
    if (config.version < 3) {
      config.version = 3;
      if (config.muteHotkey < 0 || config.muteHotkey > 300) config.muteHotkey = 41;
      if (!mConfigFile->save()) getSelf().getLogger().warn("Could not migrate Levi Voice Chat settings.");
    }
    if (config.muteHotkey < 0 || config.muteHotkey > 300) config.muteHotkey = 41;
    mMenuAppearance = config.menuAppearance;
    if (mMenuAppearance != "comfortable" &&
        mMenuAppearance != "compact" &&
        mMenuAppearance != "high_contrast") {
      mMenuAppearance = "comfortable";
    }
    logInfo("Loaded Levi Voice Chat settings.");
    return true;
  }

  bool enable() {
    mUiEnabled = true;
    mClient.setRosterChangedCallback([this]() {
      refreshGroupMenu();
    });
    mClient.setStatusChangedCallback(
        [this](std::string title, std::string detail, GroupStatusLevel level) {
          setGroupStatus(std::move(title), std::move(detail), level);
        });

    const auto config = configSnapshot();
    const bool groupsRegistered =
        pl::modmenu::ModuleBuilder(kModuleId, "Voice Chat Groups")
          .modId(getSelf().getId())
          .description("Open the separate in-game group menu with the GROUP HUD button.")
          .defaultEnabled(true)
          .hideInHudEditor(true)
          .onToggle(onModuleToggle)
          .registerModule();

    const bool settingsRegistered =
        groupsRegistered &&
        pl::modmenu::ModuleBuilder(kSettingsModuleId, "Voice Chat Settings")
          .modId(getSelf().getId())
          .description("Microphone permission, HUD appearance, and mute controls.")
          .defaultEnabled(true)
          .onConfigChanged(onSettingsConfigChanged)
          .registerModule();

    if (!groupsRegistered || !settingsRegistered) {
      logError("Failed to register Levi Voice Chat menus.");
      unregisterUi();
      mUiEnabled = false;
      return false;
    }

    if (!pl::modmenu::setConfigSchemaJson(kSettingsModuleId, buildSettingsSchema(config).dump())) {
      logError("Failed to register Voice Chat Settings.");
      unregisterUi();
      mUiEnabled = false;
      return false;
    }

    if (!registerHudButtons()) {
      logError("Failed to register Levi Voice Chat HUD buttons.");
      unregisterUi();
      mUiEnabled = false;
      return false;
    }

    registerInputCallbacks();
    logInfo("Voice Chat enabled. Tap GROUP in-game to open Create / Join / Members / Server.");
    return true;
  }

  bool disable() {
    mUiEnabled = false;
    mClient.stop();
    setGroupMenuVisible(false);
    unregisterUi();
    return true;
  }

  bool unload() {
    mUiEnabled = false;
    mClient.stop();
    setGroupMenuVisible(false);
    unregisterUi();
    {
      std::lock_guard lock(mUiMutex);
      mCreatePassword.clear();
      mJoinPassword.clear();
      mEditingField = InputField::None;
      mHitTargets.clear();
    }
    std::lock_guard lock(mConfigMutex);
    mConfigFile.reset();
    return true;
  }

private:
  enum class GroupPage : int { Create = 0, Join = 1, Members = 2, Server = 3 };
  enum class InputField : int {
    None, CreateName, CreatePassword, JoinName, JoinPassword,
    ServerHost, ServerPort, ServerFingerprint, Nickname
  };
  struct HitTarget {
    float x{};
    float y{};
    float w{};
    float h{};
    std::string action;
  };

  ll::mod::NativeMod &mSelf;
  std::mutex mConfigMutex;
  std::optional<pl::config::ConfigFile<levivoice::VoiceChatConfig>> mConfigFile;
  std::string mCreatePassword;
  std::string mJoinPassword;
  std::string mMicStatus = "Not checked";
  std::string mGroupStatusTitle = "NOT CONNECTED";
  std::string mGroupStatusDetail = "Create a group or join one to start voice chat.";
  GroupStatusLevel mGroupStatusLevel = GroupStatusLevel::Info;
  std::string mMenuAppearance = "comfortable";
  std::atomic_bool mGroupMenuVisible{false};
  std::atomic_bool mUiEnabled{false};
  std::atomic_bool mInputCallbacksRegistered{false};
  std::atomic_int mGroupPage{static_cast<int>(GroupPage::Create)};
  std::mutex mUiMutex;
  InputField mEditingField = InputField::None;
  std::vector<HitTarget> mHitTargets;
  VoiceClient mClient;

  levivoice::VoiceChatConfig configSnapshot() {
    std::lock_guard lock(mConfigMutex);
    if (!mConfigFile) return {};
    return mConfigFile->value();
  }

  static json textNode(const std::string &id, const std::string &key,
                       const std::string &category, const std::string &section,
                       const std::string &title, const std::string &description,
                       const std::string &placeholder, const std::string &current,
                       int maxLength) {
    return json{
      {"id", id}, {"key", key}, {"category", category}, {"section", section},
      {"title", title}, {"description", description}, {"type", "text"},
      {"default_value", current}, {"current_value", current},
      {"placeholder", placeholder}, {"max_length", maxLength}
    };
  }

  static json sectionNode(const std::string &id, const std::string &category,
                          const std::string &title, const std::string &description) {
    return json{
      {"id", id}, {"category", category}, {"title", title},
      {"description", description}, {"type", "section"}
    };
  }

  static json infoNode(const std::string &id, const std::string &category,
                       const std::string &title, const std::string &description) {
    return json{
      {"id", id}, {"category", category}, {"title", title},
      {"description", description}, {"type", "info"}
    };
  }

  static json buttonNode(const std::string &id, const std::string &key,
                         const std::string &category, const std::string &title,
                         const std::string &description,
                         const std::string &actionValue = "true") {
    return json{
      {"id", id}, {"key", key}, {"category", category}, {"title", title},
      {"description", description}, {"type", "button"},
      {"action_value", actionValue}
    };
  }

  json buildGroupSchema(const levivoice::VoiceChatConfig &config) const {
    json schema = {
      {"version", 2},
      {"default_category", "members"},
      {"categories", json::array({
        {
          {"id", "members"},
          {"title", "Group Members"},
          {"description", "See everyone currently connected and their microphone mute status."}
        },
        {
          {"id", "create"},
          {"title", "Create Group"},
          {"description", "Create a public or password-protected voice room."}
        },
        {
          {"id", "join"},
          {"title", "Join Group"},
          {"description", "Join a voice room that already exists."}
        },
        {
          {"id", "connection"},
          {"title", "Server"},
          {"description", "Configure the shared relay connection and leave the current group."}
        }
      })},
      {"nodes", json::array()}
    };

    const auto members = mClient.membersSnapshot();
    if (members.empty()) {
      schema["nodes"].push_back(infoNode("members_empty", "members",
          "No active group", "Create a group or join one to see its members here."));
    } else {
      schema["nodes"].push_back(infoNode("members_count", "members",
          "Group members (" + std::to_string(members.size()) + "/10)",
          "Names and microphone mute status update while you are connected."));
      for (std::size_t index = 0; index < members.size(); ++index) {
        const auto &member = members[index];
        const std::string title = member.nickname +
            (member.nickname == config.nickname ? " (You)" : "");
        const std::string status = member.muted ? "MICROPHONE MUTED" : "MICROPHONE UNMUTED";
        schema["nodes"].push_back(infoNode("member_" + std::to_string(index),
            "members", title, status));
      }
    }

    // Create Group contains only the fields and action needed to create a room.
    schema["nodes"].push_back(sectionNode("create_group_details", "create",
        "New group", "Choose a unique room name. Add a password only if you want to restrict access."));
    schema["nodes"].push_back(textNode("create_group_name", "createGroupName", "create",
        "New group", "Group name", "Up to 32 characters. Group names are case-insensitive.",
        "e.g. Weekend Squad", config.createGroupName, 32));
    schema["nodes"].push_back(textNode("create_group_password", "createPassword", "create",
        "New group", "Optional group password", "Leave blank for a public group. Otherwise use 8–128 characters. Kept in memory only.",
        "Optional password", mCreatePassword, 128));
    schema["nodes"].push_back(buttonNode("create_action", "createNow", "create",
        "Create Group & Connect", "Reserve the group name and join your new room.", "create"));

    // Join Group contains only the fields and action needed to join a room.
    schema["nodes"].push_back(sectionNode("join_group_details", "join",
        "Join an existing group", "Enter the group name. Leave the password blank for public groups."));
    schema["nodes"].push_back(textNode("join_group_name", "joinGroupName", "join",
        "Join an existing group", "Group name", "Ask the group creator for the exact name.",
        "Enter group name", config.joinGroupName, 32));
    schema["nodes"].push_back(textNode("join_group_password", "joinPassword", "join",
        "Join an existing group", "Optional group password", "Leave blank for public groups. Protected groups need their 8–128 character password.",
        "Password (if required)", mJoinPassword, 128));
    schema["nodes"].push_back(buttonNode("join_action", "joinNow", "join",
        "Join Group", "Join this group by name, and enter a password only if it is protected.", "join"));

    // Shared server details appear once, and disconnect is not duplicated on both tabs.
    schema["nodes"].push_back(sectionNode("server_connection", "connection",
        "Relay connection", "Use the same relay details as the other people in your group."));
    schema["nodes"].push_back(textNode("server_host", "serverHost", "connection",
        "Relay connection", "Voice server", "Relay hostname only, without https://.",
        "voice.example.com", config.serverHost, 253));
    schema["nodes"].push_back(textNode("server_port", "serverPort", "connection",
        "Relay connection", "Server port", "TLS WebSocket port. Usually 443.",
        "443", config.serverPort, 5));
    schema["nodes"].push_back(textNode("server_fingerprint", "certificateSha256", "connection",
        "Relay connection", "TLS certificate SHA-256", "Paste the 64-character fingerprint from your relay admin.",
        "64 hexadecimal characters", config.certificateSha256, 64));
    schema["nodes"].push_back(textNode("server_nickname", "nickname", "connection",
        "Relay connection", "Your nickname", "This is the name shown to other group members.",
        "Player", config.nickname, 24));
    schema["nodes"].push_back(buttonNode("connection_leave", "leaveGroup", "connection",
        "Leave Voice Group", "Disconnect from your current group.", "leave"));
    return schema;
  }

  json buildSettingsSchema(const levivoice::VoiceChatConfig &config) const {
    json schema = {
      {"version", 2},
      {"default_category", "microphone"},
      {"categories", json::array({
        {
          {"id", "microphone"},
          {"title", "Microphone"},
          {"description", "Check that LeviLauncher can access your microphone."}
        },
        {
          {"id", "appearance"},
          {"title", "Appearance"},
          {"description", "Choose the look of the Levi Voice Chat HUD buttons."}
        },
        {
          {"id", "controls"},
          {"title", "Controls"},
          {"description", "Configure the keyboard shortcut for the mute toggle."}
        }
      })},
      {"nodes", json::array()}
    };

    const std::string statusTitle = "Microphone permission: " + mMicStatus;
    const std::string statusDescription =
        mMicStatus == "Allowed"
          ? "LeviLauncher can open the microphone. You are ready to use voice chat."
          : (mMicStatus == "Not allowed"
              ? "Microphone access was blocked. Allow it in Android Settings, then check again."
              : "Press Check Microphone. If access is missing, Android shows its microphone permission dialog over the running game.");

    schema["nodes"].push_back(infoNode("microphone_status", "microphone",
        statusTitle, statusDescription));
    schema["nodes"].push_back(buttonNode("microphone_check", "checkMicrophonePermission",
        "microphone", "Check Microphone Permission",
        "Verify that Android allows LeviLauncher to open the microphone.", "check"));
    schema["nodes"].push_back(infoNode("microphone_help", "microphone",
        "Need to allow it?",
        "The Android permission dialog appears over Minecraft. If Android has permanently blocked requests, open LeviLauncher app permissions in Android Settings and allow Microphone."));

    json appearance = {
      {"id", "menu_appearance"},
      {"key", "menuAppearance"},
      {"category", "appearance"},
      {"section", "Menu appearance"},
      {"title", "HUD button style"},
      {"description", "Choose the visual style used by the VC, Mute, and Push-to-talk buttons."},
      {"type", "choice"},
      {"style", "segmented"},
      {"default_value", "comfortable"},
      {"current_value", config.menuAppearance},
      {"options", json::array({
        {{"value", "comfortable"}, {"label", "Comfortable"}, {"description", "Larger buttons with a clear accent."}},
        {{"value", "compact"}, {"label", "Compact"}, {"description", "Smaller, tighter HUD buttons."}},
        {{"value", "high_contrast"}, {"label", "High Contrast"}, {"description", "Stronger contrast and borders."}}
      })}
    };
    schema["nodes"].push_back(appearance);
    schema["nodes"].push_back(infoNode("appearance_help", "appearance",
        "Menu layout",
        "Create Group, Join Group, Server, and Group Members each have their own tab. These settings do not contain group names or passwords."));
    schema["nodes"].push_back(json{
      {"id", "mute_hotkey"}, {"key", "muteHotkey"}, {"category", "controls"},
      {"section", "Microphone controls"}, {"title", "Mute / unmute hotkey"},
      {"description", "Press a key to toggle the same mute button shown on the touchscreen. Default: M."},
      {"type", "keybind"}, {"default_value", std::to_string(config.muteHotkey)},
      {"current_value", std::to_string(config.muteHotkey)}
    });
    schema["nodes"].push_back(infoNode("controls_help", "controls",
        "One shared toggle",
        "Tapping the MUTE HUD button or pressing its assigned keyboard key changes the same mute state."));
    return schema;
  }

  bool registerHudButtons() {
    unregisterHudButtons();
    const auto config = configSnapshot();
    float scale = 1.0f;
    if (mMenuAppearance == "compact") scale = 0.92f;
    else if (mMenuAppearance == "high_contrast") scale = 1.08f;

    const std::string microphoneIcon =
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path fill='#FFFFFF' d='M12 14a3 3 0 0 0 3-3V5a3 3 0 0 0-6 0v6a3 3 0 0 0 3 3zm5-3a5 5 0 0 1-10 0H5a7 7 0 0 0 6.1 6.93V21h1.8v-3.07A7 7 0 0 0 19 11z'/><path fill='#FFFFFF' d='M12 2a3 3 0 0 0-3 3v6a3 3 0 0 0 6 0V5a3 3 0 0 0-3-3z'/></svg>";
    const std::string mutedMicrophoneIcon =
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path fill='#FFFFFF' d='M12 14a3 3 0 0 0 3-3V5a3 3 0 0 0-6 0v6a3 3 0 0 0 3 3zm5-3a5 5 0 0 1-10 0H5a7 7 0 0 0 6.1 6.93V21h1.8V17.93A7 7 0 0 0 19 11z'/><path d='M3 3l18 18' stroke='#FFFFFF' stroke-width='2.2' stroke-linecap='round'/></svg>";
    const std::string groupIcon =
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path fill='#FFFFFF' d='M9 11a3.5 3.5 0 1 0 0-7 3.5 3.5 0 0 0 0 7zm7-1a3 3 0 1 0 0-6 3 3 0 0 0 0 6zM9 13c-3.2 0-7 1.6-7 4v3h13v-3c0-2.4-3-4-6-4zm7-1c-.5 0-1 .04-1.5.12 1.4.86 2.5 2.2 2.5 3.88v4h5v-3c0-2.8-3.1-5-6-5z'/></svg>";

    const bool muteRegistered =
        pl::modmenu::ButtonBuilder(kMuteButton, "Mute / Unmute Microphone")
          .moduleId(kModuleId).modId(getSelf().getId()).label("MUTE")
          .androidKeyCode(config.muteHotkey)
          .behavior(pl::modmenu::ButtonBehavior::Toggle)
          .stylePreset(pl::modmenu::ButtonStylePreset::Accent)
          .styleColors(0xFF15382E, 0xFF742B32,
                       mMenuAppearance == "high_contrast" ? 0xFFFFFFFF : 0xFF55D6A0)
          .textColor(0xFFF7FFFB).activeTextColor(0xFFFFFFFF)
          .svgIcon(microphoneIcon, false).activeSvgIcon(mutedMicrophoneIcon)
          .sizeScale(1.52f, scale).onEvent(onButtonEvent).registerButton();

    const bool groupRegistered = muteRegistered &&
        pl::modmenu::ButtonBuilder(kMembersButton, "Open Voice Chat Groups")
          .moduleId(kModuleId).modId(getSelf().getId()).label("GROUP")
          .behavior(pl::modmenu::ButtonBehavior::Click)
          .stylePreset(pl::modmenu::ButtonStylePreset::Accent)
          .styleColors(0xFF1E3045, 0xFF274A68,
                       mMenuAppearance == "high_contrast" ? 0xFFFFFFFF : 0xFF70B7F5)
          .textColor(0xFFF4F9FF).activeTextColor(0xFFFFFFFF)
          .svgIcon(groupIcon, false).sizeScale(1.52f, scale)
          .onEvent(onButtonEvent).registerButton();

    if (!muteRegistered || !groupRegistered) {
      unregisterHudButtons();
      return false;
    }
    return true;
  }

  void unregisterHudButtons() {
    pl::modmenu::unregisterButton(kOpenMenuButton);
    pl::modmenu::unregisterButton(kMembersButton);
    pl::modmenu::unregisterButton(kMuteButton);
    pl::modmenu::unregisterButton("levi_voice_chat.ptt");
  }

  static void onModuleToggle(std::string_view id, bool enabled) {
    if (id == kModuleId && !enabled) {
      auto &self = instance();
      self.mClient.stop();
      self.setGroupMenuVisible(false);
    }
  }

  static void onSettingsConfigChanged(std::string_view id, std::string_view key,
                                      std::string_view value) {
    if (id == kSettingsModuleId) instance().handleSettingsConfigChanged(key, value);
  }

  static void onButtonEvent(std::string_view id, pl::modmenu::ButtonEvent event,
                            float value) {
    instance().handleButtonEvent(id, event, value);
  }

  void handleGroupConfigChanged(std::string_view key, std::string_view value) {
    if (key == "createPassword") {
      mCreatePassword.assign(value);
      return;
    }
    if (key == "joinPassword") {
      mJoinPassword.assign(value);
      return;
    }
    if (key == "createNow" && value == "create") {
      startGroup(true);
      return;
    }
    if (key == "joinNow" && value == "join") {
      startGroup(false);
      return;
    }
    if (key == "leaveGroup") {
      mClient.stop();
      logInfo("Left voice group.");
      return;
    }

    std::lock_guard lock(mConfigMutex);
    if (!mConfigFile) return;
    auto &config = mConfigFile->value();
    if (key == "serverHost") config.serverHost.assign(value);
    else if (key == "serverPort") config.serverPort.assign(value);
    else if (key == "certificateSha256") config.certificateSha256.assign(value);
    else if (key == "nickname") config.nickname.assign(value);
    else if (key == "createGroupName") config.createGroupName.assign(value);
    else if (key == "joinGroupName") config.joinGroupName.assign(value);
    else return;
    if (!mConfigFile->save())
      getSelf().getLogger().warn("Could not save Voice Chat Groups form values.");
  }

  void startGroup(bool create) {
    const MicPermissionResult permission =
        checkOrRequestMicrophonePermission(mSelf.getJavaVM(), true);
    if (permission != MicPermissionResult::Granted) {
      updateMicrophoneStatus(permission);
      logWarn("Allow LeviLauncher microphone permission, then tap Create or Join again.");
      setGroupStatus("MICROPHONE PERMISSION NEEDED",
                     "Allow microphone access, then tap Create Group or Join Group again.",
                     GroupStatusLevel::Info);
      refreshGroupMenu();
      return;
    }
    updateMicrophoneStatus(MicPermissionResult::Granted);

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
      settings.groupName = create ? config.createGroupName : config.joinGroupName;
      {
        std::lock_guard uiLock(mUiMutex);
        password = create ? mCreatePassword : mJoinPassword;
      }
    }

    if (mClient.active()) {
      logWarn("Leave the current group or wait for the connection attempt to finish.");
      setGroupStatus(mClient.connected() ? "ALREADY IN A CALL" : "CONNECTING TO GROUP CALL",
                     "Leave your current group call before switching groups.",
                     GroupStatusLevel::Error);
      return;
    }
    const bool started = mClient.start(
        std::move(settings), std::move(password), create ? "create" : "join");
    if (started) {
      std::lock_guard lock(mUiMutex);
      if (create) mCreatePassword.clear();
      else mJoinPassword.clear();
    }
    refreshGroupMenu();
  }

  void handleSettingsConfigChanged(std::string_view key, std::string_view value) {
    if (key == "checkMicrophonePermission" && value == "check") {
      const MicPermissionResult permission =
          checkOrRequestMicrophonePermission(mSelf.getJavaVM(), true);
      updateMicrophoneStatus(permission);
      refreshSettingsSchema();
      refreshGroupMenu();
      return;
    }

    if (key == "menuAppearance") {
      if (value != "comfortable" && value != "compact" && value != "high_contrast") return;
      mMenuAppearance = value;
      {
        std::lock_guard lock(mConfigMutex);
        if (!mConfigFile) return;
        mConfigFile->value().menuAppearance = mMenuAppearance;
        if (!mConfigFile->save()) getSelf().getLogger().warn("Could not save Voice Chat appearance setting.");
      }
      registerHudButtons();
      return;
    }
    if (key == "muteHotkey") {
      int keyCode = -1;
      try { keyCode = std::stoi(std::string(value)); }
      catch (...) { logWarn("Ignoring invalid mute hotkey value."); return; }
      if (keyCode < 0 || keyCode > 300) { logWarn("Ignoring invalid Android key code."); return; }
      {
        std::lock_guard lock(mConfigMutex);
        if (!mConfigFile) return;
        mConfigFile->value().muteHotkey = keyCode;
        if (!mConfigFile->save()) getSelf().getLogger().warn("Could not save the mute hotkey.");
      }
      registerHudButtons();
      logInfo("Mute hotkey updated to Android key code %d.", keyCode);
    }
  }

  void handleButtonEvent(std::string_view id, pl::modmenu::ButtonEvent event,
                         float value) {
    if (id == kMembersButton && event == pl::modmenu::ButtonEvent::Click) {
      setGroupMenuVisible(!mGroupMenuVisible.load());
    } else if (id == kMuteButton && event == pl::modmenu::ButtonEvent::StateChanged) {
      const bool muted = value > 0.5f;
      mClient.setMuted(muted);
      logInfo("Microphone %s.", muted ? "muted" : "unmuted");
    }
  }

  void registerInputCallbacks() {
    if (mInputCallbacksRegistered.exchange(true)) return;
    pl::input::registerTouchCallback([](const pl::input::TouchEvent &event) {
      return instance().handleTouchEvent(event);
    });
    pl::input::registerTextInputCallback([](const pl::input::TextInputEvent &event) {
      return instance().handleTextInput(event);
    });
    pl::input::registerKeyCallback([](const pl::input::KeyEvent &event) {
      return instance().handleKeyInput(event);
    });
  }

  void setGroupMenuVisible(bool visible) {
    if (!visible) {
      mGroupMenuVisible = false;
      {
        std::lock_guard lock(mUiMutex);
        mEditingField = InputField::None;
        mHitTargets.clear();
      }
      pl::input::hideKeyboard();
      std::vector<pl::modmenu::DrawCommand> empty;
      pl::modmenu::submitDrawCommands(kModuleId, empty);
      return;
    }

    if (!mGroupMenuVisible.exchange(true)) {
      mGroupPage = static_cast<int>(mClient.connected()
          ? GroupPage::Members : GroupPage::Create);
    }
    refreshGroupMenu();
  }

  void setGroupStatus(std::string title, std::string detail, GroupStatusLevel level) {
    {
      std::lock_guard lock(mUiMutex);
      mGroupStatusTitle = std::move(title);
      mGroupStatusDetail = std::move(detail);
      mGroupStatusLevel = level;
    }
    refreshGroupMenu();
  }

  void refreshGroupMenu() {
    if (!mGroupMenuVisible.load() || !mUiEnabled.load() || mSelf.isUnloaded()) return;
    const auto surface = pl::modmenu::getHudSurfaceSize();
    if (surface.width <= 0.0f || surface.height <= 0.0f) return;

    const float screenWidth = surface.width;
    const float screenHeight = surface.height;
    const GroupPage page = static_cast<GroupPage>(mGroupPage.load());
    const auto config = configSnapshot();
    std::string createPassword;
    std::string joinPassword;
    std::string groupStatusTitle;
    std::string groupStatusDetail;
    GroupStatusLevel groupStatusLevel;
    {
      std::lock_guard lock(mUiMutex);
      createPassword = mCreatePassword;
      joinPassword = mJoinPassword;
      groupStatusTitle = mGroupStatusTitle;
      groupStatusDetail = mGroupStatusDetail;
      groupStatusLevel = mGroupStatusLevel;
    }

    const float panelWidth = std::max(280.0f, std::min(760.0f, screenWidth - 36.0f));
    const float desiredHeight = (page == GroupPage::Server || page == GroupPage::Members)
        ? 650.0f : 520.0f;
    const float panelHeight = std::max(390.0f, std::min(desiredHeight, screenHeight - 36.0f));
    const float panelX = (screenWidth - panelWidth) * 0.5f;
    const float panelY = (screenHeight - panelHeight) * 0.5f;
    const float margin = 20.0f;
    const float contentX = panelX + margin;
    const float contentW = panelWidth - margin * 2.0f;
    const float headerBottom = panelY + 68.0f;
    const float tabsY = headerBottom + 10.0f;
    const float tabsH = 48.0f;
    const float bodyY = tabsY + tabsH + 18.0f;
    const float bottomY = panelY + panelHeight - 58.0f;

    std::vector<pl::modmenu::DrawCommand> commands;
    std::vector<HitTarget> targets;
    commands.reserve(64);
    targets.reserve(20);

    auto addRect = [&](pl::modmenu::DrawCommandType type, float x, float y,
                       float width, float height, std::uint32_t color,
                       float radius = 0.0f) {
      pl::modmenu::DrawCommand command{};
      command.type = type;
      command.x = x;
      command.y = y;
      command.w = width;
      command.h = height;
      command.x3 = radius;
      command.color = color;
      commands.push_back(std::move(command));
    };
    auto addText = [&](float x, float y, float size, std::uint32_t color,
                       std::string value, float width = 0.0f,
                       float height = 0.0f) {
      pl::modmenu::DrawCommand command{};
      command.type = pl::modmenu::DrawCommandType::Text;
      command.x = x;
      command.y = y;
      command.w = width;
      command.h = height;
      command.size = size;
      command.color = color;
      command.text = std::move(value);
      commands.push_back(std::move(command));
    };
    auto addHit = [&](float x, float y, float width, float height,
                      std::string action) {
      targets.push_back(HitTarget{x, y, width, height, std::move(action)});
    };
    // The full panel surface consumes taps that do not hit a control.
    // Specific controls are appended afterwards and win reverse-order hit testing.
    addHit(panelX, panelY, panelWidth, panelHeight, "panel");
    auto addButton = [&](float x, float y, float width, float height,
                         const std::string &label, bool active,
                         const std::string &action, std::uint32_t color = 0xFF263747) {
      addRect(pl::modmenu::DrawCommandType::RectFilled, x, y, width, height,
              active ? 0xFF28664D : color, 10.0f);
      addRect(pl::modmenu::DrawCommandType::Rect, x, y, width, height,
              0xFF5A9B7C, 10.0f);
      addText(x, y, 18.0f, 0xFFF5FAF7, label, width, height);
      addHit(x, y, width, height, action);
    };
    auto addStatusCard = [&](float y) {
      const std::uint32_t background = groupStatusLevel == GroupStatusLevel::Success
          ? 0xFF17382D
          : (groupStatusLevel == GroupStatusLevel::Error ? 0xFF3D2429 : 0xFF203344);
      const std::uint32_t foreground = groupStatusLevel == GroupStatusLevel::Success
          ? 0xFF75E2AF
          : (groupStatusLevel == GroupStatusLevel::Error ? 0xFFFF9999 : 0xFFB9D9EE);
      addRect(pl::modmenu::DrawCommandType::RectFilled, contentX, y,
              contentW, 58.0f, background, 9.0f);
      addRect(pl::modmenu::DrawCommandType::Rect, contentX, y,
              contentW, 58.0f, foreground, 9.0f);
      addText(contentX + 12.0f, y + 22.0f, 15.0f, foreground,
              groupStatusTitle, contentW - 24.0f, 20.0f);
      addText(contentX + 12.0f, y + 44.0f, 12.0f, 0xFFE0E8EF,
              groupStatusDetail, contentW - 24.0f, 18.0f);
    };
    auto addField = [&](float y, const std::string &label,
                        const std::string &value, const std::string &placeholder,
                        const std::string &action) {
      const float fieldH = 68.0f;
      addText(contentX + 4.0f, y + 18.0f, 15.0f, 0xFFAEBCC8, label);
      addRect(pl::modmenu::DrawCommandType::RectFilled, contentX, y + 25.0f,
              contentW, 42.0f, 0xFF172331, 9.0f);
      addRect(pl::modmenu::DrawCommandType::Rect, contentX, y + 25.0f,
              contentW, 42.0f, 0xFF3B5368, 9.0f);
      const std::string shown = value.empty() ? placeholder : value;
      addText(contentX + 14.0f, y + 52.0f, 17.0f,
              value.empty() ? 0xFF78899A : 0xFFF1F6FA, shown);
      addHit(contentX, y + 25.0f, contentW, 42.0f, action);
      return fieldH;
    };

    // Dim the world behind a native, touchable group-management panel.
    addRect(pl::modmenu::DrawCommandType::RectFilled, 0.0f, 0.0f,
            screenWidth, screenHeight, 0x99060A10);
    addRect(pl::modmenu::DrawCommandType::RectFilled, panelX, panelY,
            panelWidth, panelHeight, 0xF1141E29, 18.0f);
    addRect(pl::modmenu::DrawCommandType::Rect, panelX, panelY,
            panelWidth, panelHeight, 0xFF405A70, 18.0f);
    addRect(pl::modmenu::DrawCommandType::RectFilled, panelX + 2.0f,
            panelY + 2.0f, panelWidth - 4.0f, 5.0f, 0xFF35C98A, 3.0f);
    addText(panelX + 22.0f, panelY + 43.0f, 26.0f,
            0xFFF3F7FB, "VOICE CHAT");
    addText(panelX + 22.0f, panelY + 60.0f, 13.0f,
            0xFF95A9BA, mClient.connected() ? "GROUP CALL ACTIVE" : (mClient.active() ? "CONNECTING TO GROUP CALL" : "NOT IN A CALL"));
    addButton(panelX + panelWidth - 62.0f, panelY + 14.0f,
              42.0f, 40.0f, "X", false, "close", 0xFF56323A);

    const std::array<std::string, 4> tabLabels{"CREATE", "JOIN", "MEMBERS", "SERVER"};
    const std::array<std::string, 4> tabActions{"tab:create", "tab:join", "tab:members", "tab:server"};
    const float tabGap = 7.0f;
    const float tabW = (contentW - tabGap * 3.0f) / 4.0f;
    for (int i = 0; i < 4; ++i) {
      const bool active = static_cast<int>(page) == i;
      const float x = contentX + i * (tabW + tabGap);
      addButton(x, tabsY, tabW, tabsH, tabLabels[static_cast<std::size_t>(i)],
                active, tabActions[static_cast<std::size_t>(i)],
                active ? 0xFF245540 : 0xFF263747);
    }

    if (page == GroupPage::Create) {
      float y = bodyY + 2.0f;
      y += addField(y, "GROUP NAME", config.createGroupName,
                    "Tap to enter a unique group name", "field:create_name");
      y += 8.0f;
      y += addField(y, "OPTIONAL PASSWORD", createPassword.empty()
                        ? "" : std::string(createPassword.size(), '*'),
                    "Blank = public group", "field:create_password");
      y += 12.0f;
      addButton(contentX, y, contentW, 54.0f, "CREATE GROUP & START CALL",
                false, "create", 0xFF1F6549);
      addText(contentX + 4.0f, y + 78.0f, 15.0f, 0xFF9DADBC,
              "Creating the group starts its live call automatically.");
      addStatusCard(y + 100.0f);
    } else if (page == GroupPage::Join) {
      float y = bodyY + 2.0f;
      y += addField(y, "GROUP NAME", config.joinGroupName,
                    "Tap to enter the existing group name", "field:join_name");
      y += 8.0f;
      y += addField(y, "OPTIONAL PASSWORD", joinPassword.empty()
                        ? "" : std::string(joinPassword.size(), '*'),
                    "Blank = public group", "field:join_password");
      y += 12.0f;
      addButton(contentX, y, contentW, 54.0f, "JOIN GROUP & START CALL",
                false, "join", 0xFF245B80);
      addText(contentX + 4.0f, y + 78.0f, 15.0f, 0xFF9DADBC,
              "Joining starts the live call automatically. Passwords are needed only for protected groups.");
      addStatusCard(y + 100.0f);
    } else if (page == GroupPage::Members) {
      const auto members = mClient.membersSnapshot();
      const float listY = bodyY + 2.0f;
      const float listBottom = bottomY - 62.0f;
      const float available = std::max(60.0f, listBottom - listY);
      const float rowH = std::min(46.0f, available / 10.0f);
      if (members.empty()) {
        addText(contentX + 4.0f, listY + 34.0f, 20.0f, 0xFFEAF0F5,
                mClient.connected() ? "Call connected. Waiting for members..." : "You're not in a call.");
        addText(contentX + 4.0f, listY + 64.0f, 15.0f, 0xFF9DADBC,
                "Create or join a group to enter its call automatically.");
      } else {
        addText(contentX + 4.0f, listY + 18.0f, 15.0f, 0xFF9DADBC,
                "LIVE CALL MEMBERS  ·  " + std::to_string(members.size()) + "/10");
        for (std::size_t index = 0; index < members.size() && index < 10; ++index) {
          const auto &member = members[index];
          const float rowY = listY + 28.0f + static_cast<float>(index) * rowH;
          const bool muted = member.muted;
          const std::uint32_t rowColor = index % 2 == 0 ? 0xFF1A2938 : 0xFF203141;
          addRect(pl::modmenu::DrawCommandType::RectFilled,
                  contentX, rowY, contentW, rowH - 4.0f, rowColor, 8.0f);
          pl::modmenu::DrawCommand dot{};
          dot.type = pl::modmenu::DrawCommandType::CircleFilled;
          dot.x = contentX + 18.0f;
          dot.y = rowY + (rowH - 4.0f) * 0.5f;
          dot.size = 6.0f;
          dot.color = muted ? 0xFFFF7777 : 0xFF51D69A;
          commands.push_back(std::move(dot));
          const std::string nickname = member.nickname +
              (member.nickname == config.nickname ? "  (YOU)" : "");
          addText(contentX + 36.0f, rowY + (rowH - 4.0f) * 0.5f + 6.0f,
                  17.0f, 0xFFF1F5F9, nickname);
          addText(contentX + contentW - 12.0f,
                  rowY + (rowH - 4.0f) * 0.5f + 5.0f,
                  14.0f, muted ? 0xFFFF8585 : 0xFF66DDA5,
                  muted ? "MUTED" : "LIVE", -1.0f);
        }
      }
      addButton(contentX, bottomY - 52.0f, contentW, 48.0f,
                "END CALL & LEAVE GROUP", false, "leave", 0xFF63313A);
    } else {
      float y = bodyY + 2.0f;
      addText(contentX + 4.0f, y + 14.0f, 15.0f, 0xFF8FE0B6,
              "VOICE CHAT RELAY");
      addText(contentX + 4.0f, y + 34.0f, 13.0f, 0xFFAEBCC8,
              "Not your Minecraft world server.");
      addText(contentX + 4.0f, y + 51.0f, 13.0f, 0xFFAEBCC8,
              "Everyone in your group uses the same relay details.");
      y += 64.0f;
      y += addField(y, "VOICE SERVER HOST", config.serverHost,
                    "Enter relay hostname (no https://)", "field:server_host");
      y += 3.0f;
      y += addField(y, "TLS PORT", config.serverPort,
                    "Usually 443", "field:server_port");
      y += 3.0f;
      y += addField(y, "CERTIFICATE SHA-256", config.certificateSha256,
                    "Paste the 64-character certificate fingerprint", "field:server_fingerprint");
      y += 3.0f;
      y += addField(y, "YOUR NICKNAME", config.nickname,
                    "Name shown to group members", "field:nickname");
      addText(contentX + 4.0f, y + 2.0f, 14.0f,
              mMicStatus == "Allowed" ? 0xFF66DDA5 : 0xFFFFC078,
              "MICROPHONE: " + mMicStatus);
      const float buttonsY = std::min(y + 28.0f, bottomY - 54.0f);
      const float buttonGap = 8.0f;
      const float halfW = (contentW - buttonGap) * 0.5f;
      addButton(contentX, buttonsY, halfW, 48.0f,
                "CHECK MIC", false, "mic_check", 0xFF245B80);
      addButton(contentX + halfW + buttonGap, buttonsY, halfW, 48.0f,
                "END CALL", false, "leave", 0xFF63313A);
    }

    addText(panelX + panelWidth * 0.5f, panelY + panelHeight - 18.0f,
            14.0f, 0xFF8193A3, "Tap a field to type  ·  Tap X to close",
            contentW, 24.0f);

    {
      std::lock_guard lock(mUiMutex);
      mHitTargets = std::move(targets);
    }
    pl::modmenu::submitDrawCommands(kModuleId, commands);
  }

  void setGroupPage(GroupPage page) {
    {
      std::lock_guard lock(mUiMutex);
      mEditingField = InputField::None;
    }
    pl::input::hideKeyboard();
    mGroupPage = static_cast<int>(page);
    refreshGroupMenu();
  }

  bool handleTouchEvent(const pl::input::TouchEvent &event) {
    if (!mUiEnabled.load() || !mGroupMenuVisible.load()) return false;
    if (event.action != 0) return true;

    std::string action;
    bool hit = false;
    {
      std::lock_guard lock(mUiMutex);
      for (auto it = mHitTargets.rbegin(); it != mHitTargets.rend(); ++it) {
        if (event.x >= it->x && event.x <= it->x + it->w &&
            event.y >= it->y && event.y <= it->y + it->h) {
          action = it->action;
          hit = true;
          break;
        }
      }
    }
    if (!hit) {
      setGroupMenuVisible(false);
      return true;
    }

    if (action == "panel") {
      // A background/label tap inside the panel must not dismiss it.
      return true;
    }
    if (action == "close") {
      setGroupMenuVisible(false);
    } else if (action == "tab:create") {
      setGroupPage(GroupPage::Create);
    } else if (action == "tab:join") {
      setGroupPage(GroupPage::Join);
    } else if (action == "tab:members") {
      setGroupPage(GroupPage::Members);
    } else if (action == "tab:server") {
      setGroupPage(GroupPage::Server);
    } else if (action == "field:create_name") {
      beginEdit(InputField::CreateName);
    } else if (action == "field:create_password") {
      beginEdit(InputField::CreatePassword);
    } else if (action == "field:join_name") {
      beginEdit(InputField::JoinName);
    } else if (action == "field:join_password") {
      beginEdit(InputField::JoinPassword);
    } else if (action == "field:server_host") {
      beginEdit(InputField::ServerHost);
    } else if (action == "field:server_port") {
      beginEdit(InputField::ServerPort);
    } else if (action == "field:server_fingerprint") {
      beginEdit(InputField::ServerFingerprint);
    } else if (action == "field:nickname") {
      beginEdit(InputField::Nickname);
    } else if (action == "create") {
      startGroup(true);
    } else if (action == "join") {
      startGroup(false);
    } else if (action == "leave") {
      mClient.stop();
      logInfo("Left voice group.");
      setGroupStatus("LEFT VOICE GROUP", "You are disconnected from the voice group.",
                     GroupStatusLevel::Info);
      refreshGroupMenu();
    } else if (action == "mic_check") {
      checkMicrophoneFromUi();
    }
    return true;
  }

  void beginEdit(InputField field) {
    {
      std::lock_guard lock(mUiMutex);
      mEditingField = field;
    }
    setGroupFieldValue(field, "");
    pl::input::showKeyboard();
    refreshGroupMenu();
  }

  void finishEdit() {
    {
      std::lock_guard lock(mUiMutex);
      mEditingField = InputField::None;
    }
    pl::input::hideKeyboard();
    refreshGroupMenu();
  }

  std::string groupFieldValue(InputField field) {
    switch (field) {
      case InputField::CreateName: return configSnapshot().createGroupName;
      case InputField::CreatePassword: {
        std::lock_guard lock(mUiMutex);
        return mCreatePassword;
      }
      case InputField::JoinName: return configSnapshot().joinGroupName;
      case InputField::JoinPassword: {
        std::lock_guard lock(mUiMutex);
        return mJoinPassword;
      }
      case InputField::ServerHost: return configSnapshot().serverHost;
      case InputField::ServerPort: return configSnapshot().serverPort;
      case InputField::ServerFingerprint: return configSnapshot().certificateSha256;
      case InputField::Nickname: return configSnapshot().nickname;
      default: return {};
    }
  }

  void setGroupFieldValue(InputField field, const std::string &value) {
    if (field == InputField::CreatePassword || field == InputField::JoinPassword) {
      std::lock_guard lock(mUiMutex);
      if (field == InputField::CreatePassword) mCreatePassword = value;
      else mJoinPassword = value;
      return;
    }

    std::lock_guard lock(mConfigMutex);
    if (!mConfigFile) return;
    auto &config = mConfigFile->value();
    switch (field) {
      case InputField::CreateName: config.createGroupName = value; break;
      case InputField::JoinName: config.joinGroupName = value; break;
      case InputField::ServerHost: config.serverHost = value; break;
      case InputField::ServerPort: config.serverPort = value; break;
      case InputField::ServerFingerprint: config.certificateSha256 = value; break;
      case InputField::Nickname: config.nickname = value; break;
      default: return;
    }
    if (!mConfigFile->save())
      getSelf().getLogger().warn("Could not save Voice Chat form value.");
  }

  std::size_t fieldMaxLength(InputField field) const {
    switch (field) {
      case InputField::CreateName:
      case InputField::JoinName: return 32;
      case InputField::CreatePassword:
      case InputField::JoinPassword: return 128;
      case InputField::ServerHost: return 253;
      case InputField::ServerPort: return 5;
      case InputField::ServerFingerprint: return 64;
      case InputField::Nickname: return 24;
      default: return 0;
    }
  }

  void appendToEditingField(const std::string &text) {
    InputField field;
    {
      std::lock_guard lock(mUiMutex);
      field = mEditingField;
    }
    if (field == InputField::None || text.empty()) return;
    std::string value = groupFieldValue(field);
    const std::size_t maxLength = fieldMaxLength(field);
    if (value.size() >= maxLength) return;
    value.append(text.data(), std::min(text.size(), maxLength - value.size()));
    setGroupFieldValue(field, value);
    refreshGroupMenu();
  }

  void eraseLastCharacter(InputField field) {
    std::string value = groupFieldValue(field);
    if (value.empty()) return;
    do {
      value.pop_back();
    } while (!value.empty() &&
             (static_cast<unsigned char>(value.back()) & 0xC0) == 0x80);
    setGroupFieldValue(field, value);
    refreshGroupMenu();
  }

  bool handleTextInput(const pl::input::TextInputEvent &event) {
    if (!mUiEnabled.load() || !mGroupMenuVisible.load()) return false;
    appendToEditingField(event.text);
    std::lock_guard lock(mUiMutex);
    return mEditingField != InputField::None;
  }

  bool handleKeyInput(const pl::input::KeyEvent &event) {
    if (!mUiEnabled.load() || !mGroupMenuVisible.load() ||
        !event.isKeyDown) return false;
    InputField field;
    {
      std::lock_guard lock(mUiMutex);
      field = mEditingField;
    }
    if (field == InputField::None) return false;
    if (event.keyCode == 67) {
      eraseLastCharacter(field);
      return true;
    }
    if (event.keyCode == 66 || event.keyCode == 4) {
      finishEdit();
      return true;
    }
    return false;
  }

  void updateMicrophoneStatus(MicPermissionResult result) {
    switch (result) {
      case MicPermissionResult::Granted:
        mMicStatus = "Allowed";
        logInfo("Android microphone permission is available.");
        break;
      case MicPermissionResult::Requested:
        mMicStatus = "Permission prompt opened";
        logInfo("Android microphone permission prompt opened over Minecraft.");
        break;
      case MicPermissionResult::Denied:
        mMicStatus = "Not allowed";
        logWarn("Microphone access is not allowed.");
        break;
      default:
        mMicStatus = "Launcher permission request unavailable";
        logWarn("Could not reach the active Minecraft Activity to request microphone permission.");
        break;
    }
  }

  void checkMicrophoneFromUi() {
    const MicPermissionResult permission =
        checkOrRequestMicrophonePermission(mSelf.getJavaVM(), true);
    updateMicrophoneStatus(permission);
    refreshSettingsSchema();
    refreshGroupMenu();
  }

  void refreshGroupSchema() {
    refreshGroupMenu();
  }

  void refreshSettingsSchema() {
    if (!mSelf.isUnloaded()) {
      const auto config = configSnapshot();
      pl::modmenu::setConfigSchemaJson(kSettingsModuleId, buildSettingsSchema(config).dump());
    }
  }

  void unregisterUi() {
    setGroupMenuVisible(false);
    unregisterHudButtons();
    pl::modmenu::clearConfigSchema(kModuleId);
    pl::modmenu::clearConfigSchema(kSettingsModuleId);
    pl::modmenu::unregisterModule(kModuleId);
    pl::modmenu::unregisterModule(kSettingsModuleId);
  }
};

} // namespace

PL_REGISTER_MOD(VoiceMod, VoiceMod::instance())