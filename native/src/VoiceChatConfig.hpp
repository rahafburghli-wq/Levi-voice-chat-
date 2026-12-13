#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <pl/Config.hpp>

namespace levivoice {
struct VoiceChatConfig {
  int version = 1;
  std::string serverHost = "";
  std::string serverPort = "443";
  std::string certificateSha256 = "";
  std::string nickname = "Player";
  std::string groupName = "";
};
}

namespace pl::config {
template <> struct Schema<levivoice::VoiceChatConfig> {
  static constexpr std::string_view title = "Levi Voice Chat";
  static constexpr std::string_view description =
      "Android group voice chat. The group password is memory-only.";
  static constexpr FieldSchema field(std::string_view name) {
    if (name == "version")
      return {"Version", "Config schema version.", std::nullopt, std::nullopt, true};
    if (name == "serverHost")
      return {"Voice server host", "Hostname only. Requires WSS and certificate pinning.",
              std::nullopt, std::nullopt, false};
    if (name == "serverPort")
      return {"Voice server port", "TLS WebSocket port, usually 443.",
              1, 65535, false};
    if (name == "certificateSha256")
      return {"TLS certificate SHA-256", "64 hexadecimal characters, no colons.",
              std::nullopt, std::nullopt, false};
    if (name == "nickname")
      return {"Nickname", "Name shown to group members.",
              std::nullopt, std::nullopt, false};
    if (name == "groupName")
      return {"Group name", "Group / room name.",
              std::nullopt, std::nullopt, false};
    return {};
  }
};
}
