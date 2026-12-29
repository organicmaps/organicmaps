#include "search-v2/settings.hpp"

#include "indexer/search_delimiters.hpp"
#include "indexer/search_string_utils.hpp"

#include "coding/serdes_json.hpp"

#include "base/stl_helpers.hpp"

#include <algorithm>

namespace search::v2
{
namespace
{
using coding::JsonValue;
using strings::UniString;

/// @return The ordinal suffix of a number ("rd" of "23"), nullptr for another token. 11, 12 and 13 end like 4.
UniString const * GetOrdinalSuffix(Settings const & settings, UniString const & number)
{
  if (settings.m_ordinalSuffixes.empty() || number.empty() ||
      !base::AllOf(number, strings::IsASCIIDigit<strings::UniChar>))
    return nullptr;
  size_t const last = number.back() - '0';
  bool const teen = number.size() > 1 && number[number.size() - 2] == '1';
  return &settings.m_ordinalSuffixes[teen || last == 0 || last > 3 ? 3 : last - 1];
}

// Name abbreviations, street types and directions use separate rules.
// Every map and every query take the stop words of all the languages: no stop word may be a word which tells a
// place from another one of the bare name, like the articles ("Las Palmas" and Palmas, "Le Havre" and Havre).
// "al" of English is a workaround: the Latin names of the Arabic places keep or drop the article, so "Al-Andalus"
// misses a suburb named "Andalus"; it costs the places which it tells apart ("Al Rifai" and "Rifai").
// The articles stay the tokens of the names and of the queries, but they find nothing alone and a parse which leaves
// one out is not partial: "la motviderie" is not "Rue de la Paix".
// The place synonyms are the words of the place types which a place name or an address has with the name or not, of
// OSM (2026-12-22, samples of 38 regions, the houses whose addr:place names a place only without the word): "Tolvajos
// tanya" of the neighbourhood "Tolvajos" (hu, 1021 houses of Bács-Kiskun), "Toustrup" of "Tovstrup Stationsby" (da),
// "Lugar de Mazas" of "Mazas" (es, Galicia), "микрорайон Новый", "СНТ «Восход-2»" (ru), "Kolonia Waniewo" (pl), "Santa
// Rita Subdivision" (en, Philippines), "Nurme väikekoht" (et). Only the generator takes them, for addr:place, @see
// SettingsHandle::GetPlaceNameWithoutType; a word which is a part of names ("ves" of "Nová Ves") is no place synonym.
// The street types are the words of the street names of OSM (2026-12-29, 48 maps). Every map takes the ones of all the
// languages, and the main types of a language go together: with "strada" alone "Iuliu Maniu 45" finds the house of a
// "Strada Iuliu Maniu" and not the one of "Bulevardul Iuliu Maniu". No street types: a word of another language without
// its accents ("camí" of Catalan is "cami", a mosque of Turkish), the abbreviations of one letter ("u.", "v.", "c/").
// The Lithuanian names have "g." only, the German "gasse" of the street keys, so "gatvė" is its synonym.
/// @todo Armenian and Georgian: a lane is "Name I", the same as the street "Name" without the types. Arabic: a street
/// goes before the towns of its name, "الفردوس" of Kuwait.
constexpr char kBuiltInConfig[] = R"({
  "en" : {
    "query_synonyms": {
      "st": ["saint"],
      "saint": ["st"],
      "dr": ["doctor"]
    },
    "ordinal_suffixes": ["st", "nd", "rd", "th"],
    "ordinal_words": [
      "first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth", "ninth", "tenth",
      "eleventh", "twelfth", "thirteenth", "fourteenth", "fifteenth", "sixteenth", "seventeenth", "eighteenth",
      "nineteenth", "twentieth"
    ],
    "direction_aliases": {
      "n": "north",
      "s": "south",
      "e": "east",
      "w": "west",
      "ne": "north east",
      "nw": "north west",
      "se": "south east",
      "sw": "south west",
      "northeast": "north east",
      "northwest": "north west",
      "southeast": "south east",
      "southwest": "south west"
    },
    "building_parts": [
      "building", "bldg", "bld", "bl", "unit", "block", "blk"
    ],
    "unit_words": [
      "apartment", "apt", "floor", "rm", "room", "ste", "suite", "unit"
    ],
    "stopwords": [
      "a", "al", "an", "am", "and", "at", "d", "i", "in", "is", "m", "no", "of", "on", "or", "s", "the", "to"
    ],
    "street_query_synonyms": {"str": "street"},
    "place_synonyms": {"village": [], "subdivision": []},
    "street_synonyms": {
      "street": ["st"],
      "avenue": ["ave", "av"],
      "square": ["sq"],
      "road": ["rd"],
      "route": ["rt"],
      "boulevard": ["blvd", "blvrd"],
      "drive": ["dr"],
      "highway": ["hwy"],
      "lane": ["ln"],
      "way": [],

      "parkway": ["pkwy"],
      "freeway": ["fwy"],
      "court": ["ct"],
      "trail": ["trl"],
      "plaza": ["plz"],
      "circle": ["cir"],
      "place": ["pl"],

      "alley": ["aly"],
      "driveway": ["dvwy"],
      "expressway": ["expy"],
      "motorway": ["mwy"],
      "crossing": ["xing"],
      "terrace": ["ter"],
      "turnpike": ["tpke"]
    }
  },
  "be": {
    "street_query_synonyms": {
      "ал": "алея",
      "наб": "набярэжная",
      "пр": ["праспект", "праезд"],
      "пл": "плошча",
      "туп": "тупік",
      "ш": "шаша"
    },
    "stopwords": [
      "я"
    ],
    "street_synonyms": {
      "вуліца": ["вул"],
      "завулак": ["зав"],
      "праспект": [],
      "праезд": [],
      "набярэжная": [],
      "тупік": [],
      "алея": [],
      "плошча": [],
      "шаша": [],
      "дарога": []
    }
  },
  "ru": {
    "place_synonyms": {"микрорайон": ["мкр", "мкрн"], "снт": [], "тсн": [], "днп": [], "днт": [], "ст": []},
    "query_synonyms": {
      "св": ["святой", "святого", "святая", "святые", "святых", "свято"],
      "б": ["большая", "большой"],
      "бол": ["большая", "большой"],
      "м": ["малая", "малый"],
      "мал": ["малая", "малый"],
      "нов": ["новая", "новый"],
      "стар": ["старая", "старый"]
    },
    "street_query_synonyms": {
      "пр": ["проспект", "проезд"]
    },
    "building_parts": [
      "корпус", "литер", "литера", "строение", "блок"
    ],
    "building_part_prefixes": [
      "корп", "кор", "лит", "стр", "бл", "к", "с"
    ],
    "unit_words": ["квартира", "кв"],
    "house_words": [
      "дом", "д"
    ],
    "stopwords": [
      "а", "в", "го", "е", "и", "к", "о", "с", "я"
    ],
    "street_synonyms": {
      "улица": ["ул"],
      "переулок": ["п", "пер"],
      "проспект": ["прт", "пркт", "просп"],
      "аллея": ["ал"],
      "бульвар": ["бул", "буль", "бульв"],
      "площадь": ["пл"],
      "проезд": [],
      "шоссе": ["ш"],
      "тупик": ["туп"],
      "тракт": ["тр"],
      "набережная": ["наб"],
      "квартал": ["кв"],
      "дорога": ["дор"]
    }
  },
  "de": {
    "query_synonyms": {
      "st": ["sankt"],
      "sankt": ["st"],
      "saint": ["sankt"]
    },
    "unit_words": [
      "whg", "wohnung"
    ],
    "stopwords": [
      "am", "an",
      "da", "das", "dem", "den", "der", "des", "die", "du",
      "ein", "er", "es", "im", "in", "ja", "und", "wo", "zu"
    ],
    "street_equals": {
      "straße": "str",
      "gasse": "g",
      "allee": "al",
      "platz": "pl"
    },
    "street_synonyms": {
      "straße": ["str"],
      "weg": ["wg"],
      "gasse": ["g"],
      "allee": ["al", "alle"],
      "platz": ["pl"],
      "brücke": ["br"],
      "pfad": [],
      "chaussee": ["ch"],
      "markt": [],
      "kreis": ["kr", "krs"]
    }
  },
  "fr": {
    "building_parts": [
      "bis", "ter"
    ],
    "unit_words": [
      "appartement", "appt"
    ],
    "stopwords": [
      "au", "aux", "de", "des", "du", "et"
    ],
    "articles": [
      "la", "le"
    ],
    "street_synonyms": {
      "allée": ["all"],
      "avenue": ["av"],
      "boulevard": ["bd"],
      "chemin": ["ch"],
      "impasse": ["imp"],
      "place": ["pl"],
      "rue": ["r"],
      "route": ["rte"],
      "sentier": ["sent"]
    }
  },
  "es": {
    "stopwords": [
      "de"
    ],
    "place_synonyms": {"lugar": []},
    "articles": [
      "la"
    ],
    "query_synonyms": {
      "ntra": ["nuestra"],
      "sra": ["senora"],
      "sta": ["santa"]
    },
    "street_synonyms": {
      "avenida": ["av", "avda"],
      "calle": [],
      "camino": ["cam"],
      "carrera": ["cra"],
      "pasaje": ["pje", "psj"],
      "plaza": ["pza"]
    }
  },
  "pt": {
    "query_synonyms": {
      "cel": ["coronel"],
      "dr": ["doutor"],
      "dra": ["doutora"],
      "eng": ["engenheiro"],
      "pres": ["presidente"],
      "prof": ["professor"],
      "profa": ["professora"],
      "sto": ["santo"]
    },
    "street_query_synonyms": {"r": "rua"},
    "street_synonyms": {
      "rua": [],
      "avenida": [],
      "rodovia": ["rod"],
      "estrada": ["estr"],
      "travessa": ["trav"],
      "alameda": [],
      "praça": ["pca"]
    }
  },
  "it": {
    "stopwords": [
      "dei", "di"
    ],
    "articles": [
      "la", "le"
    ],
    "street_synonyms": {
      "via": [],
      "viale": [],
      "piazza": [],
      "corso": [],
      "piazzale": [],
      "vicolo": []
    }
  },
  "ca": {
    "street_synonyms": {
      "carrer": [],
      "avinguda": [],
      "plaça": [],
      "passeig": ["pg"],
      "passatge": ["ptge"],
      "carretera": ["ctra"]
    }
  },
  "ro": {
    "street_query_synonyms": {"str": "strada", "bd": "bulevardul"},
    "street_synonyms": {
      "strada": [],
      "bulevardul": [],
      "aleea": [],
      "calea": [],
      "intrarea": [],
      "splaiul": [],
      "piața": []
    }
  },
  "nl": {
    "query_synonyms": {
      "st": ["sint"]
    }
  },
  "uk": {
    "street_query_synonyms": {
      "ал": "алея",
      "наб": "набережна",
      "пл": "площа",
      "пр": ["проспект", "провулок", "проїзд"],
      "туп": "тупик",
      "ш": "шосе"
    },
    "street_synonyms": {
      "вулиця": ["вул"],
      "алея": [],
      "набережна": [],
      "площа": [],
      "проспект": [],
      "провулок": [],
      "проїзд": [],
      "тупик": [],
      "шосе": []
    }
  },
  "tr": {
    "street_synonyms": {
      "caddesi": ["cd", "cad", "cadde"],
      "sokak": ["sokağı", "sk", "sok"],
      "bulvarı": ["blv", "bulvar"]
    }
  },
  "hu": {
    "place_synonyms": {"tanya": []},
    "street_synonyms": {
      "utca": [],
      "út": [],
      "körút": ["krt"],
      "köz": [],
      "sétány": []
    }
  },
  "lv": {
    "street_synonyms": {
      "iela": [],
      "prospekts": [],
      "bulvāris": [],
      "dambis": [],
      "ceļš": []
    }
  },
  "lt": {
    "street_query_synonyms": {
      "prospektas": "pr",
      "takas": "tak",
      "kelias": "kel",
      "skersgatvis": "skg"
    },
    "street_synonyms": {"gasse": ["gatvė"]}
  },
  "da": {
    "place_synonyms": {"stationsby": [], "gårde": []}
  },
  "pl": {
    "street_synonyms": {"ulica": ["ul"]},
    "place_synonyms": {"kolonia": []}
  },
  "et": {
    "place_synonyms": {"väikekoht": []}
  },
  "kk": {
    "street_synonyms": {
      "улица": ["көшесі", "көше"],
      "проспект": ["даңғылы", "даңғыл"],
      "переулок": ["тұйығы", "тұйық"],
      "проезд": ["өткелі"],
      "площадь": ["алаңы"]
    }
  },
  "ky": {
    "street_synonyms": {
      "улица": ["көчөсү", "көчө"]
    }
  },
  "vi": {
    "street_synonyms": {"đường": []}
  },
  "id": {
    "street_synonyms": {"jalan": ["jl", "jln"]}
  }
}
)";

UniString ToString(std::string_view utf8)
{
  return NormalizeAndSimplifyString(utf8);
}

std::string const & GetString(JsonValue const & value)
{
  CHECK(value.is_string(), ());
  return value.get_string();
}

template <typename Fn>
void ForEachObjectField(JsonValue const & config, char const * name, Fn && fn)
{
  auto const & object = config.get_object();
  auto const it = object.find(name);
  if (it == object.end())
    return;
  CHECK(it->second.is_object(), (name));
  for (auto const & [key, value] : it->second.get_object())
    fn(key, value);
}

template <typename Fn>
void ForEachArrayField(JsonValue const & config, char const * name, Fn && fn)
{
  auto const & object = config.get_object();
  auto const it = object.find(name);
  if (it == object.end())
    return;
  CHECK(it->second.is_array(), (name));
  for (auto const & value : it->second.get_array())
    fn(ToString(GetString(value)));
}
}  // namespace

SettingsHolder::SettingsHolder(char const * json)
{
  JsonValue doc;
  std::string_view const input(json);
  auto const error = glz::read_json(doc, input);
  CHECK(!error, (glz::format_error(error, input)));
  CHECK(doc.is_object(), ());

  // JsonValue preserves object order: earlier languages and synonyms take priority.
  int priority = 0;
  for (auto const & [language, config] : doc.get_object())
  {
    CHECK(config.is_object(), (language));
    auto [settingsIt, newLanguage] = m_settings.try_emplace(language);
    if (newLanguage)
      m_languages.push_back(language);

    Settings & settings = settingsIt->second;
    ForEachObjectField(config, "street_synonyms", [&](std::string const & key, JsonValue const & synonyms)
    {
      UniString const name = ToString(key);
      settings.m_streetSynonyms.emplace(name, UniString{}, priority++);
      CHECK(synonyms.is_array(), (key));
      for (auto const & synonym : synonyms.get_array())
        settings.m_streetSynonyms.emplace(ToString(GetString(synonym)), name, priority++);
    });
    ForEachObjectField(config, "street_query_synonyms", [&](std::string const & key, JsonValue const & value)
    {
      auto & synonyms = settings.m_streetQuerySynonyms[ToString(key)];
      if (value.is_array())
        for (auto const & synonym : value.get_array())
          synonyms.push_back(ToString(GetString(synonym)));
      else
        synonyms.push_back(ToString(GetString(value)));
    });
    ForEachObjectField(config, "query_synonyms", [&](std::string const & key, JsonValue const & values)
    {
      CHECK(values.is_array(), (key));
      auto & synonyms = settings.m_querySynonyms[ToString(key)];
      for (auto const & value : values.get_array())
        synonyms.push_back(ToString(GetString(value)));
    });

    ForEachArrayField(config, "stopwords", [&](UniString word)
    {
      settings.m_stopwordMaxLen = std::max(settings.m_stopwordMaxLen, word.size());
      settings.m_stopwords.insert(std::move(word));
    });
    ForEachArrayField(config, "articles", [&](UniString word) { settings.m_articles.insert(std::move(word)); });
    ForEachArrayField(config, "ordinal_suffixes",
                      [&](UniString suffix) { settings.m_ordinalSuffixes.push_back(std::move(suffix)); });
    CHECK(settings.m_ordinalSuffixes.empty() || settings.m_ordinalSuffixes.size() == 4, (language));
    ForEachArrayField(config, "ordinal_words",
                      [&](UniString word) { settings.m_ordinalWords.push_back(std::move(word)); });
    ForEachArrayField(config, "unit_words", [&](UniString word) { settings.m_unitWords.insert(std::move(word)); });
    ForEachArrayField(config, "house_words", [&](UniString word) { settings.m_houseWords.insert(std::move(word)); });
    ForEachObjectField(config, "place_synonyms", [&](std::string const & key, JsonValue const & synonyms)
    {
      settings.m_placeSynonyms.insert(ToString(key));
      CHECK(synonyms.is_array(), (key));
      for (auto const & synonym : synonyms.get_array())
        settings.m_placeSynonyms.insert(ToString(GetString(synonym)));
    });

    ForEachObjectField(config, "direction_aliases", [&](std::string const & key, JsonValue const & value)
    {
      auto words = ToString(GetString(value));
      SplitUniString(words, [&](UniString && word) { settings.m_directionWords.insert(std::move(word)); },
                     Delimiters());
      settings.m_directionAliases[ToString(key)] = std::move(words);
    });
    ForEachObjectField(config, "street_equals", [&](std::string const & key, JsonValue const & value) {
      settings.m_streetEquals.emplace_back(strings::ToUtf8(ToString(key)), strings::ToUtf8(ToString(GetString(value))));
    });
    ForEachArrayField(config, "building_parts",
                      [&](UniString value) { settings.m_buildingParts.insert(std::move(value)); });
    ForEachArrayField(config, "building_part_prefixes",
                      [&](UniString value) { settings.m_buildingPartPrefixes.push_back(std::move(value)); });

    // Longest first, so a glued letter splits after "корп" rather than "кор".
    std::sort(settings.m_buildingPartPrefixes.begin(), settings.m_buildingPartPrefixes.end(),
              [](UniString const & l, UniString const & r) { return l.size() > r.size(); });
  }
}

strings::UniString const * SettingsHandle::FindDirectionAlias(strings::UniString const & token) const
{
  for (auto const & settings : *this)
  {
    auto const alias = settings.m_directionAliases.find(token);
    if (alias != settings.m_directionAliases.end())
      return &alias->second;
  }
  return nullptr;
}

std::vector<strings::UniString> SettingsHandle::GetDirectionWords(strings::UniString const & token) const
{
  std::vector<strings::UniString> words;
  if (auto const * alias = FindDirectionAlias(token))
    SplitUniString(*alias, [&](strings::UniString && word) { words.push_back(std::move(word)); }, Delimiters());
  return words;
}

strings::UniString SettingsHandle::GetStreetNameAsKey(strings::UniString const & name) const
{
  return search::GetStreetNameAsKey(name, [&](strings::UniString & token, int priority)
  {
    if (auto const * alias = FindDirectionAlias(token))
      token = *alias;

    for (auto const & settings : *this)
    {
      auto const synonym = settings.m_streetSynonyms.find(token);
      if (synonym == settings.m_streetSynonyms.end())
        continue;
      token = synonym->GetKey();
      if (synonym->priority < priority)
        return synonym->priority;
    }
    return priority;
  });
}

strings::UniString SettingsHandle::GetStreetNameAsKey(std::string_view name) const
{
  return GetStreetNameAsKey(NormalizeAndSimplifyString(name));
}

std::vector<strings::UniString> SettingsHandle::GetStreetSynonyms(strings::UniString const & token, bool isPrefix) const
{
  std::vector<strings::UniString> result;
  // A letter starts too many words, a result goes without it anyway.
  if (isPrefix && token.size() < 2)
    return result;

  auto const matches = [&](strings::UniString const & name)
  { return isPrefix ? strings::StartsWith(name, token) : name == token; };
  // A key which the prefix starts itself is found by the prefix search: "улица" of "ул".
  auto const add = [&](strings::UniString const & key)
  {
    if (!key.empty() && !(isPrefix && strings::StartsWith(key, token)))
      result.push_back(key);
  };
  for (auto const & settings : *this)
  {
    auto const & types = settings.m_streetSynonyms;
    for (auto it = types.lower_bound(token); it != types.end() && matches(it->name); ++it)
      add(it->key);
    auto const & queryTypes = settings.m_streetQuerySynonyms;
    for (auto it = queryTypes.lower_bound(token); it != queryTypes.end() && matches(it->first); ++it)
      for (auto const & key : it->second)
        add(key);
  }
  return result;
}

std::vector<strings::UniString> SettingsHandle::GetStreetKeys(strings::UniString const & token) const
{
  std::vector<strings::UniString> result;
  for (auto const & settings : *this)
  {
    auto const synonym = settings.m_streetSynonyms.find(token);
    if (synonym != settings.m_streetSynonyms.end())
      result.push_back(synonym->GetKey());
    auto const querySynonym = settings.m_streetQuerySynonyms.find(token);
    if (querySynonym != settings.m_streetQuerySynonyms.end())
      result.insert(result.end(), querySynonym->second.begin(), querySynonym->second.end());
  }
  std::sort(result.begin(), result.end());
  result.erase(std::unique(result.begin(), result.end()), result.end());
  return result;
}

bool SettingsHandle::IsStreetType(strings::UniString const & token) const
{
  for (auto const & settings : *this)
    if (settings.m_streetSynonyms.contains(token))
      return true;
  return false;
}

std::vector<strings::UniString> SettingsHandle::GetQuerySynonyms(strings::UniString const & token) const
{
  std::vector<strings::UniString> result;
  for (auto const & settings : *this)
  {
    auto const it = settings.m_querySynonyms.find(token);
    if (it == settings.m_querySynonyms.end())
      continue;
    for (auto const & synonym : it->second)
      if (!IsStopWord(synonym))
        result.push_back(synonym);
  }
  std::sort(result.begin(), result.end());
  result.erase(std::unique(result.begin(), result.end()), result.end());
  return result;
}

std::optional<strings::UniString> SettingsHandle::GetOrdinal(strings::UniString const & number) const
{
  for (auto const & settings : *this)
  {
    if (auto const * suffix = GetOrdinalSuffix(settings, number))
    {
      auto ordinal = number;
      ordinal.append(*suffix);
      return ordinal;
    }
  }
  return {};
}

std::optional<strings::UniString> SettingsHandle::GetOrdinalNumber(strings::UniString const & ordinal) const
{
  strings::UniString number(ordinal.begin(),
                            std::find_if_not(ordinal.begin(), ordinal.end(), strings::IsASCIIDigit<strings::UniChar>));
  if (!IsOrdinal(number, ordinal))
    return {};
  return number;
}

bool SettingsHandle::IsOrdinal(strings::UniString const & number, strings::UniString const & ordinal) const
{
  if (ordinal.size() <= number.size() || !std::equal(number.begin(), number.end(), ordinal.begin()))
    return false;
  for (auto const & settings : *this)
  {
    auto const * suffix = GetOrdinalSuffix(settings, number);
    if (suffix && std::equal(suffix->begin(), suffix->end(), ordinal.begin() + number.size(), ordinal.end()))
      return true;
  }
  return false;
}

std::optional<strings::UniString> SettingsHandle::GetNumber(strings::UniString const & word) const
{
  if (!word.empty() && base::AllOf(word, strings::IsASCIIDigit<strings::UniChar>))
    return word;
  if (auto number = GetOrdinalNumber(word))
    return number;
  for (auto const & settings : *this)
  {
    auto const it = std::find(settings.m_ordinalWords.begin(), settings.m_ordinalWords.end(), word);
    if (it != settings.m_ordinalWords.end())
      return strings::MakeUniString(std::to_string(std::distance(settings.m_ordinalWords.begin(), it) + 1));
  }
  return {};
}

std::optional<strings::UniString> SettingsHandle::GetOrdinalWord(strings::UniString const & number) const
{
  size_t index = 0;
  if (!strings::to_size_t(strings::ToUtf8(number), index) || index == 0)
    return {};
  for (auto const & settings : *this)
    if (index <= settings.m_ordinalWords.size())
      return settings.m_ordinalWords[index - 1];
  return {};
}

bool SettingsHandle::IsSameStreetWord(strings::UniString const & word, strings::UniString const & other) const
{
  if (word == other)
    return true;
  if (auto const number = GetNumber(word))
  {
    auto const otherNumber = GetNumber(other);
    return otherNumber && *number == *otherNumber;
  }
  if (!IsStreetType(word) || !IsStreetType(other))
    return false;
  auto const keys = GetStreetKeys(other);
  for (auto const & key : GetStreetKeys(word))
    if (std::binary_search(keys.begin(), keys.end(), key))
      return true;
  return false;
}

bool SettingsHandle::IsStopWord(strings::UniString const & token) const
{
  for (auto const & settings : *this)
    if (token.size() <= settings.m_stopwordMaxLen && settings.m_stopwords.contains(token))
      return true;
  return false;
}

bool SettingsHandle::IsUnitWord(strings::UniString const & token) const
{
  for (auto const & settings : *this)
    if (settings.m_unitWords.contains(token))
      return true;
  return false;
}

bool SettingsHandle::IsHouseWord(strings::UniString const & token) const
{
  for (auto const & settings : *this)
    if (settings.m_houseWords.contains(token))
      return true;
  return false;
}

bool SettingsHandle::IsPlaceType(strings::UniString const & token) const
{
  for (auto const & settings : *this)
    if (settings.m_placeSynonyms.contains(token))
      return true;
  return false;
}

strings::UniString SettingsHandle::GetPlaceNameWithoutType(strings::UniString const & name) const
{
  // The words by their ranges in the name, so the rest keeps its own chars: "i. korzet" of "i. korzet tanya".
  Delimiters const delims;
  std::vector<std::pair<size_t, size_t>> words;
  for (size_t i = 0; i < name.size();)
  {
    if (delims(name[i]))
    {
      ++i;
      continue;
    }
    size_t j = i + 1;
    while (j < name.size() && !delims(name[j]))
      ++j;
    words.emplace_back(i, j);
    i = j;
  }
  auto const word = [&](size_t k) { return UniString(name.begin() + words[k].first, name.begin() + words[k].second); };
  if (words.size() < 2)
    return {};
  if (IsPlaceType(word(words.size() - 1)))
    return UniString(name.begin() + words.front().first, name.begin() + words[words.size() - 2].second);
  if (!IsPlaceType(word(0)))
    return {};
  // "Lugar de X" is "X".
  size_t first = 1;
  while (first + 1 < words.size() && IsStopWord(word(first)))
    ++first;
  return UniString(name.begin() + words[first].first, name.begin() + words.back().second);
}

bool SettingsHandle::IsArticle(strings::UniString const & token) const
{
  for (auto const & settings : *this)
    if (settings.m_articles.contains(token))
      return true;
  return false;
}

bool SettingsHandle::IsStreetLike(strings::UniString const & token) const
{
  if (IsStreetType(token) || FindDirectionAlias(token))
    return true;
  for (auto const & settings : *this)
    if (settings.m_directionWords.contains(token))
      return true;
  return false;
}

bool SettingsHandle::IsStopWordPrefix(strings::UniString const & token) const
{
  for (auto const & settings : *this)
  {
    if (token.size() > settings.m_stopwordMaxLen)
      continue;
    auto const it = settings.m_stopwords.lower_bound(token);
    if (it != settings.m_stopwords.end() && strings::StartsWith(*it, token))
      return true;
  }
  return false;
}

SettingsHolder const & GetBuiltinSettings()
{
  static SettingsHolder const settings(kBuiltInConfig);
  return settings;
}
}  // namespace search::v2
