#import <AVFoundation/AVFoundation.h>
#import <XCTest/XCTest.h>
#import "MWMTextToSpeech.h"
#import "TestSpeechVoiceInventory.h"

#include <CoreApi/Framework.h>

#include "LocaleTranslator.h"

@interface MWMTextToSpeech (Testing)
+ (void)setVoiceSourceForTesting:(Class)source;
@end

// These tests exercise the picker and routing text. Enumerating the simulator's installed
// speech voices can block the main thread for minutes on a fresh device.
@interface TTSVoiceMetadata : NSObject
@property(nonatomic) NSString * name;
@property(nonatomic) NSString * language;
@property(nonatomic) NSString * identifier;
@property(nonatomic) AVSpeechSynthesisVoiceQuality quality;
@property(nonatomic) AVSpeechSynthesisVoiceTraits voiceTraits;
@end

@implementation TTSVoiceMetadata

+ (instancetype)voiceNamed:(NSString *)name language:(NSString *)language
{
  TTSVoiceMetadata * voice = [self new];
  voice.name = name;
  voice.language = language;
  voice.identifier = [NSString stringWithFormat:@"test.%@.%@", language, name];
  voice.quality = AVSpeechSynthesisVoiceQualityDefault;
  return voice;
}

+ (NSArray<TTSVoiceMetadata *> *)speechVoices
{
  return @[
    [self voiceNamed:@"Eddy" language:@"en-US"], [self voiceNamed:@"Eddy" language:@"en-GB"],
    [self voiceNamed:@"Flo" language:@"en-GB"], [self voiceNamed:@"Marek" language:@"pl-PL"],
    [self voiceNamed:@"Łukasz" language:@"pl-PL"]
  ];
}

+ (NSString *)currentLanguageCode
{
  return @"en-US";
}

+ (TTSVoiceMetadata *)voiceWithIdentifier:(NSString *)identifier
{
  for (TTSVoiceMetadata * voice in [self speechVoices])
    if ([voice.identifier isEqualToString:identifier])
      return voice;
  return nil;
}

@end

void SetTestSpeechVoiceInventoryEnabled(BOOL enabled)
{
  [MWMTextToSpeech setVoiceSourceForTesting:enabled ? TTSVoiceMetadata.class : Nil];
}

@interface MWMTextToSpeechInitializationTests : XCTestCase
@end

@implementation MWMTextToSpeechInitializationTests

- (void)testXCTestHostInitializesRoutingNotificationLocale
{
  (void)[MWMTextToSpeech tts];
  XCTAssertFalse(GetFramework().GetRoutingManager().GetTurnNotificationsLocale().empty());
}

- (void)testActivationNotifiesVoiceSettingsAfterSpeechInitializes
{
  (void)[MWMTextToSpeech tts];
  XCTestExpectation * refreshed = [self expectationForNotification:MWMTextToSpeechVoicesDidChangeNotification
                                                            object:nil
                                                           handler:nil];
  [MWMTextToSpeech applicationDidBecomeActive];
  [self waitForExpectations:@[refreshed] timeout:1];
}

@end

@interface MWMTextToSpeechTest : XCTestCase
@end

@implementation MWMTextToSpeechTest

- (void)setUp
{
  [super setUp];
  SetTestSpeechVoiceInventoryEnabled(YES);
  (void)[MWMTextToSpeech tts];
  auto const locale = GetFramework().GetRoutingManager().GetTurnNotificationsLocale();
  NSUserDefaults * defaults = NSUserDefaults.standardUserDefaults;
  NSString * const languageKey = @"UserDefaultsTTSLanguageBcp47";
  NSString * const voiceKey = @"UserDefaultsTTSVoiceIdentifier";
  NSString * language = [defaults stringForKey:languageKey];
  NSString * voice = [defaults stringForKey:voiceKey];
  [defaults removeObjectForKey:languageKey];
  [defaults removeObjectForKey:voiceKey];
  [self addTeardownBlock:^{
    [defaults setObject:language forKey:languageKey];
    [defaults setObject:voice forKey:voiceKey];
    GetFramework().GetRoutingManager().SetTurnNotificationsLocale(locale);
    SetTestSpeechVoiceInventoryEnabled(NO);
  }];
}

- (void)testAvailableLanguagesAreSpeakable
{
  NSArray<MWMTTSLanguage *> * languages = [MWMTextToSpeech availableLanguages];
  XCTAssertEqualObjects([NSSet setWithArray:[languages valueForKey:@"code"]], [NSSet setWithArray:(@[@"en", @"pl"])]);
  for (MWMTTSLanguage * language in languages)
  {
    XCTAssertGreaterThan(language.title.length, 0, @"%@ has no name", language.code);
    XCTAssertGreaterThan([MWMTextToSpeech voicesForLanguage:language].count, 0, @"%@ has no voice", language.code);
    XCTAssertNotNil([MWMTextToSpeech bestVoiceForLanguage:language], @"%@ has no best voice", language.code);
  }
}

// The pickers group voices by the language the notification texts are keyed by. If two languages
// shared a voice, picking it under one of them would silently switch the notifications to the other.
- (void)testEachVoiceBelongsToASingleLanguage
{
  NSMutableDictionary<NSString *, NSString *> * languageByVoice = [NSMutableDictionary dictionary];
  for (MWMTTSLanguage * language in [MWMTextToSpeech availableLanguages])
  {
    for (MWMTTSVoice * voice in [MWMTextToSpeech voicesForLanguage:language])
    {
      NSString * other = languageByVoice[voice.identifier];
      XCTAssertNil(other, @"%@ is listed under both %@ and %@", voice.title, other, language.code);
      languageByVoice[voice.identifier] = language.code;
    }
  }
}

// Regional variants of one voice - the Eloquence set ships Eddy, Flo and others in every region of a
// language - must collapse into a single row.
- (void)testVoiceNamesAreUniqueWithinALanguage
{
  for (MWMTTSLanguage * language in [MWMTextToSpeech availableLanguages])
  {
    NSMutableSet<NSString *> * titles = [NSMutableSet set];
    for (MWMTTSVoice * voice in [MWMTextToSpeech voicesForLanguage:language])
    {
      XCTAssertFalse([titles containsObject:voice.title], @"%@ is listed twice under %@", voice.title, language.code);
      [titles addObject:voice.title];
    }
  }
}

// Plain NSString comparison puts Ł after M instead of using the displayed names' localized order.
- (void)testDisplayedVoiceNamesUseLocalizedOrder
{
  MWMTTSLanguage * language = [MWMTTSLanguage languageWithCode:@"pl" title:@"Polski"];
  NSArray<MWMTTSVoice *> * listed = [MWMTextToSpeech voicesForLanguage:language];
  XCTAssertEqualObjects([listed valueForKey:@"title"], (@[@"Łukasz", @"Marek"]), @"Locale: %@",
                        NSLocale.currentLocale.localeIdentifier);
}

// These pairs share a primary subtag but not a set of notification texts, so they must never be
// offered as alternatives for one another.
- (void)testScriptAndRegionVariantsAreDistinctLanguages
{
  NSArray<NSArray<NSString *> *> * const distinctPairs =
      @[@[@"zh-CN", @"zh-TW"], @[@"pt-PT", @"pt-BR"], @[@"es-ES", @"es-MX"]];
  for (NSArray<NSString *> * pair in distinctPairs)
  {
    std::string const first = locale_translator::bcp47ToTwineLanguage(pair[0]);
    std::string const second = locale_translator::bcp47ToTwineLanguage(pair[1]);
    XCTAssertNotEqual(first, second, @"%@ and %@ must not share a language", pair[0], pair[1]);
  }
}

- (void)testCurrentLanguageIsAvailableAndMatchesCurrentVoice
{
  MWMTTSLanguage * language = [MWMTextToSpeech currentLanguage];
  XCTAssertNotNil(language);
  XCTAssertTrue([[MWMTextToSpeech availableLanguages] containsObject:language]);

  // The settings screen shows these two side by side, so they have to describe the same voice.
  MWMTTSVoice * voice = [MWMTextToSpeech currentVoice];
  XCTAssertNotNil(voice);
  XCTAssertTrue([[MWMTextToSpeech voicesForLanguage:language] containsObject:voice], @"%@ is not offered for %@",
                voice.title, language.code);
}

- (void)testSelectingALanguageKeepsItsBestVoice
{
  for (MWMTTSLanguage * language in [MWMTextToSpeech availableLanguages])
  {
    [MWMTextToSpeech setLanguage:language];
    XCTAssertEqualObjects([MWMTextToSpeech currentLanguage], language);
    XCTAssertEqualObjects([MWMTextToSpeech currentVoice], [MWMTextToSpeech bestVoiceForLanguage:language]);
  }
}

- (void)testSelectingAVoiceSelectsItsLanguage
{
  for (MWMTTSLanguage * language in [MWMTextToSpeech availableLanguages])
  {
    for (MWMTTSVoice * voice in [MWMTextToSpeech voicesForLanguage:language])
    {
      [MWMTextToSpeech setVoice:voice];
      XCTAssertEqualObjects([MWMTextToSpeech currentVoice], voice);
      XCTAssertEqualObjects([MWMTextToSpeech currentLanguage], language, @"%@ changed the language", voice.title);
    }
  }
}

// A hand-picked voice stays in use even once a better one is installed, so anything naming the voice
// of the selected language has to read currentVoice and not bestVoiceForLanguage.
- (void)testSavedVoiceOutranksTheBestInstalledOne
{
  for (MWMTTSLanguage * language in [MWMTextToSpeech availableLanguages])
  {
    NSArray<MWMTTSVoice *> * voices = [MWMTextToSpeech voicesForLanguage:language];
    MWMTTSVoice * best = [MWMTextToSpeech bestVoiceForLanguage:language];
    MWMTTSVoice * other = nil;
    for (MWMTTSVoice * voice in voices)
      if (![voice isEqual:best])
        other = voice;
    if (!other)
      continue;

    [MWMTextToSpeech setVoice:other];
    XCTAssertEqualObjects([MWMTextToSpeech currentVoice], other, @"%@ did not stay selected", other.title);
    XCTAssertEqualObjects([MWMTextToSpeech currentLanguage], language);
  }
}

// The voice picker offers the automatic choice as a row of its own, selected exactly when no voice
// is pinned, and selecting it is the way back from a pinned one.
- (void)testOnlyAHandPickedVoiceIsPinned
{
  for (MWMTTSLanguage * language in [MWMTextToSpeech availableLanguages])
  {
    [MWMTextToSpeech setLanguage:language];
    XCTAssertFalse([MWMTextToSpeech isVoicePinned], @"%@ pinned a voice", language.code);

    for (MWMTTSVoice * voice in [MWMTextToSpeech voicesForLanguage:language])
    {
      [MWMTextToSpeech setVoice:voice];
      XCTAssertTrue([MWMTextToSpeech isVoicePinned], @"%@ was not pinned", voice.title);
    }

    [MWMTextToSpeech setLanguage:language];
    XCTAssertFalse([MWMTextToSpeech isVoicePinned], @"%@ stayed pinned", language.code);
  }
}

// The default language is picked from the tags the system reports for the preferred languages, which
// carry script and region subtags that a plain prefix test cannot tell apart.
- (void)testLanguageCodeOfSystemReportedTags
{
  using locale_translator::bcp47ToTwineLanguage;
  XCTAssertEqual(bcp47ToTwineLanguage(@"en-US"), "en");
  XCTAssertEqual(bcp47ToTwineLanguage(@"pt-BR"), "pt-BR");
  XCTAssertEqual(bcp47ToTwineLanguage(@"pt-PT"), "pt");
  XCTAssertEqual(bcp47ToTwineLanguage(@"es-MX"), "es-MX");

  // Simplified unless the script or the region says otherwise.
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh"), "zh-Hans");
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh-Hans"), "zh-Hans");
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh-Hans-CN"), "zh-Hans");
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh-CN"), "zh-Hans");
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh-Hant"), "zh-Hant");
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh-Hant-TW"), "zh-Hant");
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh-TW"), "zh-Hant");
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh-HK"), "zh-Hant");
  XCTAssertEqual(bcp47ToTwineLanguage(@"yue-HK"), "yue-HK");

  // A three-letter primary subtag is not a twine language, and must not be truncated into one.
  XCTAssertEqual(bcp47ToTwineLanguage(@"fil-PH"), "");

  // The editor's category localization asks about NSLocale identifiers, which separate the subtags
  // with an underscore.
  XCTAssertEqual(bcp47ToTwineLanguage(@"en_US"), "en");
  XCTAssertEqual(bcp47ToTwineLanguage(@"pt_BR"), "pt-BR");
  XCTAssertEqual(bcp47ToTwineLanguage(@"es_MX"), "es-MX");
  XCTAssertEqual(bcp47ToTwineLanguage(@"yue_HK"), "yue-HK");
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh-Hans_CN"), "zh-Hans");
  XCTAssertEqual(bcp47ToTwineLanguage(@"zh_TW"), "zh-Hant");
}

- (void)testLocaleIdentifiersWithPreferencesKeepTheirRegion
{
  using locale_translator::bcp47ToTwineLanguage;
  XCTAssertEqual(bcp47ToTwineLanguage(@"pt_BR@calendar=buddhist"), "pt-BR");
  XCTAssertEqual(bcp47ToTwineLanguage(@"es_MX@numbers=latn"), "es-MX");
  XCTAssertEqual(bcp47ToTwineLanguage(@"pt-Latn-BR"), "pt-BR");
  XCTAssertEqual(bcp47ToTwineLanguage(@"yue-Hant-HK"), "yue-HK");
}

- (void)testCurrentVoicePreservesTheAccentInUse
{
  // The saved UK variant must stay visible even though the device prefers the US variant.
  MWMTTSVoice * ukVoice = [MWMTTSVoice voiceWithIdentifier:@"test.en-GB.Eddy"
                                                     title:@"Eddy"
                                                    region:nil
                                                     group:MWMTTSVoiceGroupStandard];
  [MWMTextToSpeech setVoice:ukVoice];
  MWMTTSVoice * current = [MWMTextToSpeech currentVoice];
  XCTAssertEqualObjects(current.identifier, ukVoice.identifier);
  NSArray<MWMTTSVoice *> * listed = [MWMTextToSpeech voicesForLanguage:[MWMTextToSpeech currentLanguage]];
  XCTAssertTrue([listed containsObject:current]);
  XCTAssertEqual(listed.count, 2u);
}

@end
