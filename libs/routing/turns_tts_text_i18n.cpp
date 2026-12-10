#include "base/logging.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

#include <unicode/uchar.h>

namespace routing::turns::sound
{

void HungarianBaseWordTransform(std::string & hungarianString)
{
  if (hungarianString.length() == 0)
    return;

  strings::UniString myUniStr = strings::MakeUniString(hungarianString);

  std::pair<char32_t, char32_t> constexpr kToReplace[] = {{U'e', U'é'}, {U'a', U'á'}, {U'ö', U'ő'}, {U'ü', U'ű'}};
  auto & lastChar = myUniStr.back();
  for (auto [base, harmonized] : kToReplace)
  {
    if (lastChar == base)
    {
      lastChar = harmonized;
      hungarianString = strings::ToUtf8(myUniStr);
      return;
    }
  }
}

bool EndsInAcronymOrNum(strings::UniString const & myUniStr)
{
  if (myUniStr.empty())
    return false;

  size_t capitalCharsCount = 0;
  for (size_t i = myUniStr.size(); i-- > 0;)
  {
    if (strings::IsASCIISpace(myUniStr[i]))
      break;
    if (!u_isupper(myUniStr[i]) && !u_isdigit(myUniStr[i]))
      return false;
    capitalCharsCount++;
  }
  return capitalCharsCount > 0;
}

uint8_t CategorizeHungarianAcronymsAndNumbers(std::string const & hungarianString)
{
  if (hungarianString.empty())
    return 2;

  std::array<std::string_view, 14> constexpr backNames = {
      "A",  // a
      "Á",  // á
      "H",  // há
      "I",  // i
      "Í",  // í
      "K",  // ká
      "O",  // o
      "Ó",  // ó
      "U",  // u
      "Ű",  // ú
      "0",  // nulla or zéró
      "3",  // három
      "6",  // hat
      "8",  // nyolc
  };

  std::array<std::string_view, 31> constexpr frontNames = {
      // all other letters besides H and K
      "B", "C", "D", "E", "É", "F", "G", "J", "L", "M", "N", "Ö", "Ő",
      "P", "Q", "R", "S", "T", "Ú", "Ü", "V", "W", "X", "Y", "Z",
      "1",  // egy
      "2",  // kettő
      "4",  // négy
      "5",  // öt
      "7",  // hét
      "9",  // kilenc
  };

  std::array<std::string_view, 5> constexpr specialCaseFront = {
      "10",  // tíz special case front
      "40",  // negyven front
      "50",  // ötven front
      "70",  // hetven front
      "90",  // kilencven front
  };

  std::array<std::string_view, 4> constexpr specialCaseBack = {
      "20",  // húsz back
      "30",  // harminc back
      "60",  // hatvan back
      "80",  // nyolcvan back
  };

  // "100", // száz back, handled below

  // Compare the end of our string with the views above. The order is chosen
  // in priority of what would most likely cause an ending vowel sound change.
  for (auto myCase : specialCaseFront)
    if (hungarianString.ends_with(myCase))
      return 1;
  for (auto myCase : specialCaseBack)
    if (hungarianString.ends_with(myCase))
      return 2;
  if (hungarianString.ends_with("100"))
    return 2;
  for (auto myCase : frontNames)
    if (hungarianString.ends_with(myCase))
      return 1;
  for (auto myCase : backNames)
    if (hungarianString.ends_with(myCase))
      return 2;
  if (hungarianString.ends_with(' '))
    return 2;

  LOG(LWARNING, ("Unable to find Hungarian front/back for", hungarianString));
  return 2;
}

uint8_t CategorizeHungarianLastWordVowels(std::string const & hungarianString)
{
  if (hungarianString.empty())
    return 2;

  strings::UniString myUniStr = strings::MakeUniString(hungarianString);

  // scan for acronyms and numbers first (i.e. characters spoken differently than words)
  // if the last word is an acronym/number like M5, check those instead
  if (EndsInAcronymOrNum(myUniStr))
    return CategorizeHungarianAcronymsAndNumbers(hungarianString);

  strings::MakeLowerCaseInplace(myUniStr);  // this isn't an acronym, so match based on lowercase

  std::u32string_view constexpr kFront{U"eéöőüű"};
  std::u32string_view constexpr kBack{U"aáoóuú"};
  std::u32string_view constexpr kIndeterminate{U"ií"};

  bool foundIndeterminate = false;
  for (size_t i = myUniStr.size(); i-- > 0;)
  {
    auto const ch = myUniStr[i];
    if (kFront.find(ch) != std::u32string_view::npos)
      return 1;
    if (kBack.find(ch) != std::u32string_view::npos)
      return 2;
    if (kIndeterminate.find(ch) != std::u32string_view::npos)
      foundIndeterminate = true;
    if (ch == U' ')
      return foundIndeterminate ? 2 : CategorizeHungarianAcronymsAndNumbers(hungarianString);
  }

  LOG(LWARNING, ("Hungarian word not found:", hungarianString));
  return 2;
}

namespace
{
// Returns the value of a canonical Roman numeral made of I, V and X (1..39), or 0.
int ParseSmallRomanNumeral(strings::UniString const & word)
{
  std::array<std::string_view, 10> constexpr kUnits = {"", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX"};
  std::string const s = strings::ToUtf8(word);
  for (int value = 1; value < 40; ++value)
    if (s == std::string(value / 10, 'X') + std::string(kUnits[value % 10]))
      return value;
  return 0;
}
}  // namespace

std::string SpanishRoadRefForTts(std::string const & ref)
{
  std::array<std::string_view, 26> constexpr kLetterNames = {
      "a",   "be", "ce", "de", "e",    "efe", "ge", "hache", "i",   "jota",      "ka",    "ele", "eme",
      "ene", "o",  "pe", "cu", "erre", "ese", "te", "u",     "uve", "uve doble", "equis", "ye",  "zeta"};
  size_t constexpr kMaxSpelledLength = 3;

  std::string out;
  auto const appendWord = [&out](std::string_view word)
  {
    if (!out.empty())
      out.push_back(' ');
    out.append(word);
  };

  strings::UniString const s = strings::MakeUniString(ref);
  for (size_t i = 0, j = 0; i < s.size(); i = j)
  {
    j = i + 1;
    if (strings::IsASCIIDigit(s[i]))
    {
      while (j < s.size() && strings::IsASCIIDigit(s[j]))
        ++j;
      appendWord(strings::ToUtf8(strings::UniString(s.begin() + i, s.begin() + j)));
    }
    else if (u_isalpha(s[i]))
    {
      while (j < s.size() && u_isalpha(s[j]))
        ++j;
      strings::UniString const word(s.begin() + i, s.begin() + j);
      // A numeral after the prefix, like N-VI, is a road number.
      if (int const roman = out.empty() ? 0 : ParseSmallRomanNumeral(word); roman > 0)
      {
        appendWord(strings::to_string(roman));
        continue;
      }
      bool const isAcronym =
          word.size() == 1 || (word.size() <= kMaxSpelledLength &&
                               std::all_of(word.begin(), word.end(), [](char32_t c) { return u_isupper(c); }));
      if (!isAcronym)
      {
        appendWord(strings::ToUtf8(word));
        continue;
      }
      for (char32_t const c : word)
      {
        char32_t const lower = u_tolower(c);
        if (lower >= U'a' && lower <= U'z')
          appendWord(kLetterNames[lower - U'a']);
        else if (lower == U'ñ')
          appendWord("eñe");
        else
          appendWord(strings::ToUtf8(strings::UniString(1, c)));
      }
    }
  }
  return out;
}

}  // namespace routing::turns::sound
