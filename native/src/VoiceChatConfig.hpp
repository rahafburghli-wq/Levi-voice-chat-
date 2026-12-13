#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <pl/Config.hpp>

namespace levivoice {
struct VoiceChatConfig {
  int version = 3;
  int muteHotkey = 41;
  std::string serverHost = "";
  std::string serverPort = "443";
  std::string certificateSha256 = "";
  std::string nickname = "Player";
  std::string createGroupName = "";
  std::string joinGroupName = "";
  std::string menuAppearance = "comfortable";
};
}

namespace pl::config {
template <> struct Schema<levivoice::VoiceChatConfig> {
  static constexpr std::string_view title = "Voice Chat Settings";
  static constexpr std::string_view description =
      "Only microphone access and appearance preferences are stored here.";
  static constexpr FieldSchema field(std::string_view name) {
    if (name == "version")
      return {"Version", "Config schema version.", std::nullopt, std::nullopt, true};
    if (name == "muteHotkey")
      return {"Mute hotkey", "Android keyboard key used to toggle microphone mute.", 0, 300, false};
    if (name == "serverHost")
      return {"Voice server host", "Stored connection endpoint for the group menu.",
              std::nullopt, std::nullopt, false};
    if (name == "serverPort")
      return {"Voice server port", "TLS WebSocket port.", 1, 65535, false};
    if (name == "certificateSha256")
      return {"TLS certificate SHA-256", "Pinned relay certificate fingerprint.",
              std::nullopt, std::nullopt, false};
    if (name == "nickname")
      return {"Nickname", "Name shown to the group.", std::nullopt, std::nullopt, false};
    if (name == "createGroupName")
      return {"Create tab group name", "Last group name used in Create Group.",
              std::nullopt, std::nullopt, false};
    if (name == "joinGroupName")
      return {"Join tab group name", "Last group name used in Join Group.",
              std::nullopt, std::nullopt, false};
    if (name == "menuAppearance")
      return {"Menu appearance", "Visual style for Levi Voice Chat HUD buttons.",
              std::nullopt, std::nullopt, false};
    return {};
  }
};
}
