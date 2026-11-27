# Search v2 core

The `search_v2` CMake target provides Organic Maps search. The public entry point
is `search_full.hpp`, under `search::v2`. `search::Processor` searches the maps which have the v2 index with
it, see "Search of a map by its index".

## MWM feature data

POIs, streets and places use separate **local feature IDs**, starting at zero in
each partition. The paired MWM stores consecutive Streets, POIs (including
addresses), Places and Other ranges. Local IDs preserve native order within their
range. The `Type` enum orders partitions as POI, STREET and PLACE. Native IDs are
converted only at the MWM boundary through `SearchContextFull::GetNativeFeatureId`
and `GetLocalFeatureId`. Other features are outside the three search partitions.
`SearchContextFull` reads names, house numbers, types, ranks, centers and geometry
through OM's `FeaturesLoaderGuard` and `FeatureType`. Centers come directly from
features; there is no dependency on the separate OM centers table. Street distances use
`feature::GetMinDistanceMeters`, including native area and point squares.
Viewport and street-neighborhood queries use the existing MWM spatial index via
`DataSource::ForEachFeatureIndexInCoveringForMWM`.

The v2 index is one section of the MWM (`SEARCH_V2_FILE_TAG`): a container with
sections of its own. A map has this index or the v1 one (`MwmValue::HasSearchV2Index`).
The container stores separate name/postcode indexes for each partition, a POI
category index, administrative polygons and their containment index, and v2 address
relationships. POI-to-street, POI-to-place, street-to-place and place-to-parent
references use the local IDs of their source and target partitions. A reference map
keeps a slot for every source feature, or presence bits and the references of the
linked features when that is smaller: few POIs have a place of their own. The MWM header
ranges supply membership and feature counts, without separate membership
bitvectors. A candidate keeps its local ID with the errors of its match and their kinds
(`idset::Errors`) in 32 bits, so a partition holds up to 2^25 - 2 features. Candidate IDs are checked against the
current editor status after conversion to native IDs. Address joins use the search container's relationships.
No POI/place coordinates, street polylines, display names,
house-number values or feature attributes are copied into the v2 container.
Administrative polygons are the only independently serialized feature geometry.

The container is not mapped, and only its prediction blocks are loaded into memory
(8 bytes per 64 features). `SearchContextFile` opens it as a `FilesContainerR`, and
every other index reads from its section on demand through
the page cache of the reader of the map: the tries, the reference maps and
the polygon offsets are the succinct vectors of `indexer/v2`, which read the words
they need, and postings and polygons are read one record at a time. A context
keeps the last read data, so it serves one thread.

The container is built for a finished MWM, with the address and hierarchy links of
its features: see `generator/search-v2/README.md`.

The code which asks for the street or the place of a house, like reverse geocoding
and the ranker, goes through `search::LoadHouseToStreetTable` and
`LoadHouseToPlaceTable`. For a map with the v2 index they read the POI-to-street and
POI-to-place references of the container, so the links are stored once.

World with the v2 index has only the nodes of its places: names, centers and
populations of the features, no links and no boundaries of any kind
(`CitiesBoundariesTable` has nothing to load of it). A World place gives the
approximate area of a query, and is the result when no country map is there; a
country map tells the places of a feature by its address links and by the
boundaries which it has. The address of a result takes the links, and without
them the boundaries which hold the feature exactly. A query takes the features
with a link to the place, and the ones inside the rect of its boundary as weaker
evidence: the rect also holds the holes of the boundary and the neighbours of the
place.

A country search can borrow the places of World which its map does not have:
`SearchFull(context, &worldPlaces)` with the `WorldPlaces` which are made after the
World search of the query and take its place name matches: the names of World are
searched once a query for all the maps. The
borrowed places stay places of the World context, in a set of their own, so the ids,
links and stored data of the country do not change. A borrowed city or town qualifies
the features of the map inside the circle of its population; a borrowed
state or country holds every feature of a map of its affiliation. World has no
boundaries of its states and countries, so the caller tells their areas
(`StateAreas`: the rect of a state, its points, the maps which it holds), to the
search of World itself (`SearchContextFull::m_stateAreas`) and to the borrowers.
Places of another country map stay unknown.

A set of places (`BasePlaceSet`) has the places of the map, which may be results, and
the borrowed ones, which only qualify the features of the map. The joins of
`set_op.cpp` ask the set for the areas of both alike (`ForEachArea`) and for the state
which holds the whole map (`GetCoveringErrors`), and copy a set with both lists
(`CopyWith`); only the set and its context (`BasePlaceContext`) know which place is
borrowed and what World tells of it.

## Search of a map by its index

A map has the v1 search index or the v2 one, and `search::Processor` takes the
candidates of a map from the geocoder of its index: `search::GeocoderV2`
(`libs/search/geocoder_v2.hpp`) serves the maps with `MwmValue::HasSearchV2Index`,
the v1 `Geocoder` the maps with the v1 index, as it skips a map without it. With
maps of both indexes on the device both give their candidates to the same pre-ranker
and ranker, and `GeocoderV2` does not publish its candidates itself: the v1 geocoder
publishes them with the first batch of its maps, so the first results are ranked
together. Without maps of the v1 index the results of an everywhere search keep the
order of search v2 (`Ranker::EmitInOrder`): the ranker makes them, with their
addresses and titles, and does not rank them; like for v1 it puts the completions of
the names of the cities and the streets of a batch before it ("hawth" -> "Hawthorn
Avenue"). The point of the distances, the cuts and the order of the maps is the
pivot of the processor, the position of the user in the viewport, else its center
(`Search::Parameters::m_pivot`); the viewport still tells what is visible. The search of
the visible map and the downloader search go through the pre-ranker. Coordinates,
plus codes and postcode points are the ones of the processor. World has the v2 index whenever a
country map has it: the bundle brings World. An old map with the v1 index next to
that World, as after a store update before the country maps are updated, gets the
localities of the query from the search of World, see "World search".

For a query `GeocoderV2` opens World with its places, which the other maps borrow
with the affiliations of the country info getter, and every other map only while it
is searched; World tells which maps these are, see below. The places of a map (`MapPlaces`: one record of
16 bytes a place, with its kind, center, population, rank and category) are kept between the
queries until `Processor::ClearCaches`, with the edits of the query which reads them first, like the
localities of the v1 geocoder: a place deleted or restored later is taken after the next
`ClearCaches`. The registration of a map tells its index
(`MwmInfo::m_searchV2Index`), so each geocoder takes its own maps and no query opens
a map which it does not search. The search of a map is made for a query: nothing else
of a map, no handle and no set of a token, stays open between the queries. For every
v2 result the geocoder gives the
pre-ranker the token ranges of its parse, its street and its locality, and an exact
match when its match has no typo: a place which holds it by the geometry only and an
interpretation of its house number are errors of other kinds. An interpretation is complete when it takes every word of the
query: the words after the first ten, which the samples do not take
(`Tokenizer::kMaxTokens`), make every one partial. A token which the query repeats
has a set of its own: a set knows its position. Complete
interpretations come first; a partial street stands with them unless a complete
result uses a street of its name, and partial streets and places stand in when
nothing is complete. A categorial request takes the categories of the whole query,
and the street filtering parameters apply.

World is searched first, on the thread of the query: it tells where to search, and
the other maps borrow its places. The other maps are searched in parallel, by up to
4 threads of `GeocoderV2`: every search has its own handle of the map, context and
sets. What they borrow of World does not change after its search, and no search asks
the context of World: `WorldPlaces` has the name matches of the tokens of the query
and a table of the kinds, the centers, the populations and the ranks of all places of
World, read once and kept between the queries (`MapPlaces`, 2 MB of the 136 thousand
places of World); the regions of the states which the tokens
name are matched before the searches. A search asks about a borrowed place there only,
so the places may be got another way later, like the last asked ones with the features
read for the others. The searches share the kept places of the maps and the automata
of the tokens (`LevenshteinDFACache`), which are locked. The complete interpretations go in two batches, the ones of
the v1 geocoder: World with the maps of the viewport, of the position and of the
cities which the query names, when these maps are searched, then the other maps
around and the maps of the named states and countries. The results of a batch follow
the ones of the batch before, in the order of search v2 among themselves. The choice
between the complete and the partial interpretations is made over all searched maps,
so the partial ones go after the last map.

A query is cancelled through the `base::Cancellable` of the processor
(`Search::SetCancellable`): the generation of the samples checks it.

`search::ForEachOfTypesInRect` and the trace of the parses (`SearchParams::m_tracer`)
read the maps of the v1 index only: the application calls neither, their tests do.

The address of a result follows the same rule: the map of a feature tells its places.
For a result of a map with the v2 index the ranker asks
`SearchContextFull::GetParentPlaces`: the chain of the address links of the feature
(POI to street or place, street to place, place to parent), else the boundaries which
enclose it, the smallest first; a place takes the ones which are not smaller than its
own, since the point of a county is in one of its towns. The places which the map does
not hold whole (`IsOuterPlace`) are in neither of them: the links lead to such a place
for the joins of a query, "street Berlin" in the Berlin map. Neither is a unit right
after its seat (`IsSeatOfParent`): the town Grocka is "Grocka, City of Belgrade", a
village of "Grocka Urban Municipality" names the unit. A place with a link takes its
chain only: when the map names no place of it, like the unit of a seat inside a state
which the map cuts, the region names the rest, and the boundaries around the point of
a town, its own quarters, are not its parents. A map links a street to
its place only when that is not
the smallest boundary around the street: a street without a link, and a house of such a
street, takes the place of that boundary (`SearchContextFull::GetAddressPlace`), in the
joins of a query with a place like in the address of a result. The boundary index tells
it by the cell of the center of the street, and the polygon of a boundary is read only
when that cell is on its border. A context keeps these places of the last 2048 streets
(16 KiB): the samples of a query join a place with the same streets again and again.
All these places go to the address string from the
nearest one, before the region of the map: "street 5, suburb, city, region". A map
marks the places which it does not hold whole (see `generator/search-v2/README.md`),
and the region names them; when the places name a state, or the result is a state, the
region gives the country only ("Guadalajara, Jalisco, Mexico" of a map of several
states). A result of World has the
region only. A result of a map with the v1 index takes the nearest city of World, like
without v2. The ranker keeps
the maps of the results open for the query only.

### World search

World has only the nodes of its places, so its search is small and approximate. It
goes before the other maps and serves four purposes:

- **The places are results.** A city or a town which the query names is found also
  when its country map is not on the device (villages may follow), and the
  downloader search asks World only, to offer the map of the place.
- **It tells where to search.** A named city or town points at the maps around it:
  the circle of its population against the borders of a map. A named state or country
  points at the maps of its affiliation. The search of World may leave out the tokens
  around one continuous part of the query which names places and their categories
  ("Ho Chi Minh City"), so every place which a part of the query names points at its
  maps: "via Roma Torino" is a street of one of the two cities, and "hotel San Diego"
  is not stopped by a town whose name is a typo of "hotel". The POIs of World, like its
  airports, take the whole query. The 10 best places point at the maps, and the other
  maps borrow only them: the places named in full go first, then the ones which more
  tokens of the query name, then the ones of fewer typos, then the bigger ones, so
  "San Martin" and "Santa Fe" of "san martin av santa fe" go before the hundreds of
  places of "san". The first place of the most tokens goes before them all, whatever
  its name is: "Santa Cruz de la Sierra" of "santa cruz sierra hotel" is not named in
  full. A city of them goes with its state, which is not one of them when
  the cities take them all ("plymouth city massachusetts"): the states of the tokens
  which hold such a city are borrowed too, and point at nothing. Only the pointed maps, the maps around the
  viewport and the maps around the position (within 50 km, `kNearMapsDistanceM`) are
  searched, whatever the query names, and the maps of the cities go to the first batch
  with the maps of the viewport. A far map which no place of the query points at is
  not searched: it has results for every word, which would take the time and the places
  of the near ones. The v1 geocoder goes on to such maps while the near ones give too
  few results (`PreRanker::ContinueSearch`); v2 does not. The search of the visible
  map takes the maps which the viewport shows, and the results in the viewport only:
  the best results of a map are chosen among them.
- **A country search borrows its places**, see "MWM feature data": the city, the
  state or the country which the map does not have, as the circle of a population or
  as an affiliation.
- **It tells the localities of the maps with the v1 index.** The v1 geocoder takes
  the cities, the states and the countries of a query from the v1 index of World,
  which World with the v2 index does not have. The places which a part of the
  query names go to the v1 geocoder as its localities
  (`GeocoderV2::GetWorldLocalities`, `Geocoder::SetWorldLocalities`). Such a place is
  not a partial result of v2: the v1 geocoder gives it when it finds nothing inside,
  like a locality of its own index. World with the v2 index has no boundaries and no postcodes of the
  cities, so the address of a v1 result names the nearest city by its population, and
  the postcode of a city is not found in a map with the v1 index.

World never decides that a house or a POI belongs to a place: that is the exact check
of a country map, by the address links and the boundaries of its own v2 index.

World with the v1 index next to a map with the v2 one is not supported: such a World
tells `GeocoderV2` nothing, so the map borrows no place of it and is searched only
around the viewport and the position. The bundle of the application brings World of
the index which its maps have. @todo `Storage` should update World first when a
country map is updated from the v1 index to the v2 one: an Android bundle without
World keeps the World which it has downloaded.

## Prediction and native ordering

Local IDs follow the feature order of the MWM within a partition, which keeps
neighbours close: see `generator/search-v2/README.md` for the order.

The optional `PredictionIndex` stores one outward-quantized bounding rectangle
per 64 consecutive local IDs within each partition (8 bytes per block plus a small
header). The rectangles are quantized in the Mercator bounds of the map from its
header, which hold all its features, 2^16 steps a side: a step is from a part of
a meter for a small map to tens of meters for a map of thousands of kilometers.
The rect of a query is quantized the same way; one beyond the bounds of the map
matches nothing. Each partition keeps its own index. Bounds cover whole native features,
including long streets. The algorithm uses them to
reject impossible candidates before reading a feature center; survivors receive
the exact check. It also cuts a street set of more than 500 candidates to the ones
nearest to the pivot by the distance to these bounds, reading
nothing: a street of a block which reaches the viewport counts as a near one. A set
of more than 3000 candidates and 3% of the streets of the map is no street of a query:
the numbered streets of Kuwait are a few thousand, a street word of every name is more.
One token alone names a street with up to 500 candidates or 3% of the streets: "Street 2"
is a street of Kuwait, "2" or "lane" alone is not.
Ranking reads native feature centers; a context keeps the centers of
the last 1024 features it was asked for (24 KiB), since the samples and the joins of a query
ask for the center of a feature again more than half of the times. Missing prediction metadata
and modified features bypass this optimization. Its pruning benefit depends on
native locality within each block and still needs query measurements on full maps.

## Ranking

A match counts its errors by their kinds (`idset::Errors`), which are different signals for
the ranking: the typos of the names and the categories, a place nearby, which holds the match
by the geometry only while a link tells it for sure, and the structural ones, an interpretation
of a house number. A result keeps them (`SearchResult::Item::m_matchErrors`), and their count
with the left out chars of the query orders the results.

The results of a map go by the errors of their match and then by the relevance: the rank of
the sample, the matched tokens, the full name, the distance to the pivot and the
rank of the feature (`SearchResult::Item::UpdateRelevance`). A result is named in full when
the tokens which its parse takes for its name cover a whole name of it: "tower london" names
the pub "Tower" like "tower" does, while the place, the category or a left out token of a
query are not parts of a name. Nor is the state or the country of a place: "springfield
illinois" names the city "Springfield" in full. A result named in full goes before the results of as many
errors which are not: "street 1 lane 4 taima" is the street there before the house 4 of
"Street 1 Lane 2", whose sample of a house number ranks far higher. A name which is the whole
query goes before a name of a part of it: "post balzers" is the office "Post Balzers" before
a "Post" in Balzers, "street 1 lane 12" the street before the house 12 of "Street 6 Lane 1".
The street of an address is named in full the
same way: "Landstrasse 8" is the house of "Landstrasse" before the one of "Alte
Landstrasse", and a house of such a street is as whole as a name of the whole query: "Новая
улица 2" is the house before the street "2-я Новая улица", by the rank of its sample. The
street of a house number goes without its type when the query has none: "ленина 5" is the
house of "улица Ленина", "улица ленина 5" is not the one of "проспект Ленина". The
numbers of a name go in the order of the query, its words in any order: "Street 1 Lane 4 31"
is the house of "Street 1 Lane 4" before the one of "Street 4 Lane 1". Of a city and a state
(or a region) which the query names alike, in full and with as many errors, the best city goes
right before the best state (`SearchResult::PutCitiesBeforeStates`): "Istanbul", "Moscow" and
"Tehran" are the cities before their states of about as many people.

Before that the candidates of every type are cut to 16 times the asked count, to 256 at
most while fewer results are asked, by the errors, the rank of the sample and the distance
to the pivot or to the places of the sample. The names of the features are not
read for it, except for the candidates with the fewest errors which the cut is going to
drop: one of them which is named in full takes its full name to the rank of the sample, as
the relevance does, so nearer candidates with the word of a query in their longer names do
not push it out. Up to 1024 names are read for a type of a query, the names of the feature
itself and not its operator or brand, which the relevance takes too. The matched tokens and
the rank of a feature do not take part in the cut.

## Use

Load OM's classificator before constructing a context. Category search uses OM's
`CategoriesHolder` and translated synonyms from `categories.txt`, with postings
keyed by stable classificator indices. Like OM category search, a category is taken
in a name of the locales of the query only (English, the device language and the
input one) and includes its categorized subtypes; a typo is accepted like in OM
category search. No separate v2 classifier or category configuration is needed.

The index has the categories of the POIs only, and only the POI categories are
searched alone: "cafe", "bus stop", "toilet". A category of the places or the
streets ("city", "town", "island", "street", "square") finds nothing alone, unlike
v1. A category of the places qualifies a place of a name: "Santa Fe city" is the
city and not the cafe "Santa Fe". The join of a `CategorySet` keeps the places of
the set of its categories, which `MapPlaces` keeps in the record of a place (no index
has them). The category is taken in a name of the query locales only, since a
category word of another language is a word of names ("ville" of "Hôtel de Ville").
A category of the streets is a street type of their names instead ("Santa Fe st",
`Settings::IsStreetType`): as a qualifier of any street, "Street 4 Lane 1 31" took
the house of "Street 1 Lane 4".

`Settings` defines language-specific street aliases and priorities, stopwords,
ordinal and house-number rules. Its ordinal rules are not applied: the tokenizer
marks the Russian and Belarusian ordinals of street numbers itself ("1-й переулок",
"1-ы завулак"), and such a number is no house number of the query.
Generic `query_synonyms` cover name abbreviations (for example, `st` expands to
`saint`, `dr` to `doctor`, and `св` to several forms of `святой`). Street types reuse
`street_synonyms`; ambiguous abbreviations use `street_query_synonyms`, which
accepts one or several expansions without changing indexed keys. Direction
rules remain in `direction_aliases`. Russian, Belarusian and Ukrainian forms
belong to their own language settings.

POI, locality and street name queries retain the original token and expand exact
name abbreviations, including the final prefix token. Generic query-only rules
do not change stored names or street keys. Abbreviations with name expansions
survive stopword removal, and so do the stopwords of a name or a query which has
nothing else (the town "Die"). A Latin letter which is a stop word names a lettered
street: a name of such letters with street types and directions only keeps them
("Avenue D", "M Street NW"), and a query keeps such a letter next to a street type
or a direction as an optional token, which a sample leaves out for free ("avenue d
5" is a house of Avenue D, "place d italie" is "Place d'Italie"). Normalization and street-key construction reuse OM
helpers, while `Settings` defines the query vocabulary.

Postcode candidates stay in separate POI, street and place buckets. The index
has the tokens of a postcode joined from the first one, and a query token takes
the postcodes which start with it and the ones which the two tokens before it
start ("KT1 2AB"): the tokens of a postcode go in a row, and the tokens of
different postcodes of one holder make no postcode. Prefix
candidate limits count the normalized candidates across all three buckets.
Before address matching, the postcode qualifies the
named street or locality, or supplies one when the query omits its name. The
remaining query uses the ordinary street/place/house joins. A POI's own postcode
restricts POI candidates and their explicit street links; it does not broaden
the query to every address on that street. Postcode holders can also be returned
directly, with their corresponding result type. A postcode set keeps the sets of its holders of the three
types for the query, so the samples with the postcode share their joins.

Keep the `DataSource` alive for the context's lifetime. Contexts and search
objects belong to one worker: the searches of the other maps do not ask the context
of World, `WorldPlaces` tells them what they borrow. A context and its searches take the
edits of the features as they are while they search: the edits do not change during a
search, and nothing watches them. An edit resets no cache of a context: a context lives for
one query and reads the edits of its time. It asks once, when it opens, if its map has edits
(`FeatureSource::HasEdits`), and so does a lookup of the index when it starts: without edits they ask
no feature for its status, which locks the edits that the searches of the maps share. `GeocoderV2`
opens one for every map which a query
searches, World too, and closes it at the end of the query; every query of the application, a
typed letter or a move of the visible map, is a new one. Deleted/obsolete candidates are
filtered at lookup time and modified features bypass prediction. The index is immutable: the
core does not find a created feature, which has no id in the index, nor a modified
one by its new names and types.

`GeocoderV2` adds the features of the editor for the processor (`AddEdited`). Like
the retrieval of the v1 index, a token of the query takes such a feature by a word of
a name or by a type of a category of the token. The feature is a result when every
token takes it or is of a place of World which holds it ("wifi bar quahog"), in the
viewport for the search of the visible map. A candidate which the index gives by the
names or the types of a feature before its edit is dropped, and one which the tokens
still name stays with its streets and places. A feature of the editor is not joined
with a street, a house number, a postcode or a place of its map by the new data.

```cpp
#include "search-v2/search_context_full.hpp"
#include "search-v2/search_full.hpp"

#include "indexer/classificator_loader.hpp"

classificator::Load();
search::v2::SearchContextFull context(dataSource, mwmId);
search::v2::SearchFull search(context);
search::v2::Search::Parameters params;
params.m_rect = {minLon, minLat, maxLon, maxLat};
params.m_query = "coffee";
params.m_language = "en";
auto const & results = search(params);
```

The v2 API uses longitude/latitude degrees; the adapter converts to/from OM's
Mercator coordinates. Result IDs are local to their result type; use
`context.GetNativeFeatureId(type, id)` to load the corresponding feature from the
supplied MWM. `result.GetParse(item)` tells the predicate which every query token took in
the sample of the item, `PredicateT::COUNT` for a token the sample left out, and
`GetFullParse(item)` the best sample which takes every token. Results remain owned by the
search object. The container header uses
the `OMS` signature and format version 1. Prediction sections use the container
format without separate version fields. The metadata stores the feature count of
the MWM. The index is generated with `generator/search-v2`.

## Possible shared encoding improvements

- Native area streets use their existing triangle geometry. Neighborhood discovery
  currently covers their bounding rectangle; native triangle coverings could reduce
  false-positive candidates for large or concave squares without another encoding.

Regression tests are in `search_v2_tests` and the existing indexer suite. The tests
over generated maps are in `generator/search-v2/tests`, see
`generator/search-v2/README.md`.
