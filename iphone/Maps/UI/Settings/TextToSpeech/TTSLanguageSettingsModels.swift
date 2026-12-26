enum TTSLanguageSettingsSection: String {
  case languages
}

struct TTSLanguageSettingsState {
  let voices: [TTSLanguage: TTSVoice]
  let languagesWithMultipleVoices: Set<TTSLanguage>
  let languages: [TTSLanguage]
  let currentLanguage: TTSLanguage?
  let playingVoice: TTSVoice?
}

typealias TTSLanguageSettingsViewController = SettingsViewController<TTSLanguageSettingsSection, TTSLanguage>
typealias TTSLanguageSettingsSectionViewModel = SettingsSectionViewModel<TTSLanguageSettingsSection, TTSLanguage>
typealias TTSLanguageSettingsItemViewModel = SettingsItemViewModel<TTSLanguage>
