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

A token finds the names of an index with the typos of OM (`GetMaxErrorsForToken`: none
in a short token or a number, two at most) by a walk of the trie with its Levenshtein
automaton. Any char of a token may be a typo, the first one too: the automaton of the v1
search (`BuildLevenshteinDFA`) takes only the misprints of `kAllowedMisprints` there. A typo is a char of a writing system of the token (`ds::trie::Scripts`): the
automaton with an error left takes any char, so the walk skips the subtrees of the
other writing systems, by the first octet of their chars, before it reads them. The
names of World are in every writing system: a token would walk them all. Latin, Greek
and Cyrillic, whose letters look alike and stand for each other in names, are one
writing system: "Kрасное" with a Latin letter is still a typo of "красное". The ASCII
chars are of every one: a name of any writing system has digits and Latin letters.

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
searched once a query for all the maps, and so are the borrowed places which the tokens
of the query name and the tokens which make whole category names
(`Search::Parameters::m_categoryTokens`). The
borrowed places stay places of the World context, in a set of their own, so the ids,
links and stored data of the country do not change. A borrowed city or town qualifies
the features of the map inside the circle of its population, a place nearby like the other holds of
such a circle. A map which has the place itself with its boundary borrows it too: the boundary
tells the features of the place, and the circle the ones around it, which are nearby for a POI
and a house as well (`BasePlaceSet::Area::m_nearby`, `WorldPlaces::GetOwn`: the place of the same
population at the same point). Such a feature is around the place and not of it: the place does
not hold it for the signals of the places of a result (`WorldPlaces::ForEachHolding`), so its
name is no name of a place of the feature. The circle of the town Valentín Alsina, 10 km, is a half of Buenos
Aires: "valentin alsina armenia" is the street "Armenia" of the town, not a shop in Palermo, and
"9 rue du 8 mai 1945 l'haÿ-les-roses" is the house of that town, not the one of Maisons-Alfort. A borrowed
state or country holds every feature of a map of its affiliation. World has no
boundaries of its states and countries, so the caller tells their areas
(`StateAreas`: the rect of a state, its points, the maps which it holds: the maps of its affiliation by
its default, international or English name, also up to the separators, "United States" are the "United
States of America" of the maps, "Schweiz/Suisse/Svizzera/Svizra" is "Schweiz, Suisse, Svizzera, Svizra"), to the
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
together. That is the case while a map with the v1 index takes part in the query: it is around
the viewport or the position (in the viewport for the search of the visible map). An old map far away takes
no part: it does not change the order of the results around the user, and the v1 geocoder searches it like
a far map with the v2 index, when the maps of the query have too few exact results
(`GeocoderV2::NeedV1Geocoder`); its results go after the ones of search v2. A far old map which a place of
World named by the query points at takes part then: "Berlin Alexanderplatz" from Buenos Aires is ranked with
the old map of Berlin, and "av Santa Fe", which names the cities of New Mexico and of Granada too, is not
ranked with their old maps, as the avenue of Buenos Aires is an exact result.
Without a map of the v1 index in the query the results of an everywhere search go by the
final rank of search v2 (see Ranking), the ones of all the maps at once
(`Ranker::EmitInOrder`): the ranker makes them, with their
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
(`Tokenizer::kMaxTokens`), make it partial unless the address of the result has them
(`SearchContext::GetAddressCutTokens`). The tail of a long address is its places, its postcode
and its country, "…, Oregon, 97209, United States": a word of a name of a place which holds the
result (by the links of the map, a state of World by its regions, a borrowed place by its
circle) or its postcode, of the result, its street or its place, without typos. A token which the query repeats
has a set of its own: a set knows its position. Complete
interpretations come first; a partial street stands with them unless a complete
result uses a street of its name, and partial streets and places stand in when
nothing is complete: every one of them unless another one reads all its tokens the same way
and takes more of the query. A house uses the street by its address, or near it when it tells no street and
has the whole number: "Avinguda de Peris i Valero 10, 46004 Valencia" is the avenue, which has no house 10, and
not the houses 10 around it. The street of "springfield evergren drive 99" stands in for its
city; a misspelled "Preston Road" of "opportunity way, reston, va" does not hide the city
Reston, though it leaves out a char less. A categorial request takes the categories of the whole query,
and the street filtering parameters apply: the POIs of its types only are candidates of a map
(`Search::Parameters::m_poiTypes`), so a subway station is not cut by the nearer restaurants "Subway".

The numbers of an address are left out one by one, the least important one first: a postcode, then the house number,
then only the street is left. The samples have all these readings, and the order is up to `GeocoderV2`. A house whose
reading has its number, with its street, its place or its name, and leaves out a postcode only
(`SearchResult::IsWithoutPostcode`: words in a row which look like a postcode, not right before the house number)
stands in before its street, like the complete result of the query without the postcode: "Avenida Apoquindo 3960 202,
Santiago 7550112" is the house 3960, though the map has not the postcode, or has it on another street. The street
stays next to it. A street whose name or its start the query has with the house number leaves none: "25 de mayo 1234"
is no house 25 of "Avenida de Mayo". The far maps give complete results only.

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
of the tokens (`LevenshteinDFACache`), which are locked. For the v1 ranker the complete
interpretations go in two batches, the ones of
the v1 geocoder: World with the maps of the viewport, of the position and of the
cities which the query names, when these maps are searched, then the other maps
around and the maps of the named states and countries. The choice
between the complete and the partial interpretations is made over all searched maps,
so the partial ones go after the last map. The final rank of search v2 takes the results
of all the maps at once, so its first results wait for the last map.

The threads of a query: the thread of the processor searches World, then the other
maps by passes, the near maps and, when they have too few exact results, the far ones.
The maps of a pass are searched on the workers of `GeocoderV2`, a map a worker, while
the thread of the query waits; the only map of a pass is searched on the thread of the
query. There are as many workers as the cores, from two to four (`kMaxWorkers`), made
by the first query which needs them.

The workers which the maps of a pass leave free search them by lanes
(`GeocoderV2::kMapLanes`, two; `Search::operator()` with helpers). A lane is one more
search of the same map, with its own handle, context and sets, on its own thread. The
only map of a pass goes by the thread of the query and a worker, each of two maps by
two of four workers, three and more maps by one lane each. A map gets no more lanes
than the free workers, so a map which waits for its lanes on a worker always has them.
The workers go to the maps first: two lanes make a map about 1.4 times faster, as
every lane reads the query again and has its own caches, while two maps at once are
about 1.8 times faster than one after another.

The lanes of a map share its work, and its results stay the ones of one search:

- Every lane reads the query: its tokens, their sets and its samples. The sets of the
  tokens belong to a context, and a context serves one thread.
- The lanes take the samples by families, the heaviest family first and the next free
  one each (`SamplesGenerator::GetFamily`): a family is the samples of the same street
  tokens, else of the same first sets, so its lane reuses the lookups and the joins
  which they share.
- The first search gives the candidates of the lanes to the cut in the order of the
  samples: the cut and the results are the ones of one search.
- The lanes make the results of the kept candidates, the next free one each.

A searched map is locked once a lane and World once a query: every handle of a map
which is locked together with another one is one more `MwmValue` with its files and
readers. So the lookups of a context go by its own handle
(`SearchContextFull::GetFeatures`), the geocoder reads the features of the results by
the context too, and the other maps read the types and the centers of the borrowed
places of World from a table of the query (`GeocoderV2::m_borrowed`), not from World.
The v1 ranker, which makes the results after the searches, opens the maps by itself.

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
not hold whole (`IsOuterPlace`) go after the ones of the map: the links lead to such a place
for the joins of a query, "street Berlin" in the Berlin map. The region of the map names an
outer state, and an address leaves out an outer division, like the Regierungsbezirk of a
map. The region may not name an outer city, town or village, the city of a city map
(`IsOuterLocality`): the address keeps it unless the region names it, Tokyo of the
`Japan_Kanto_Tokyo` map, whose region is "Kantō Region, Japan", but not "Berlin" of
"Berlin, Germany". The holders of the ranking take an outer locality and no other outer
place: World has the city of a city map as a place of the map and does not hold its features
by it (`WorldPlaces::GetOwn`): "new york broadway" in the map of New York takes the
popularity of the city, not of the state. An address has no unit right after its seat either
(`IsSeatOfParent`): the town Grocka is "Grocka, City of Belgrade", a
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
  full. It is the order of this choice (`GetSearchPlaces` of the geocoder, of all the
  place candidates of World), not of the results: the search of World gives its
  candidates by the final rank, the first places of this order are the places of World
  among the results, and they go by the final rank there. A city of them goes with its state, which is not one of them when
  the cities take them all ("plymouth city massachusetts"): the states of the tokens
  which hold such a city are borrowed too, and point at nothing. A full UK postcode of the query points at the map
  of its postcode points like a city ("Nero G4 9HS" is in Glasgow, `GeocoderV2::AddPostcodeMaps`): a postcode of
  tokens of letters and digits, not a number, which is a house number more often. The pointed maps, the maps
  around the viewport and the maps around the position (within 50 km, `kNearMapsDistanceM`) are
  searched whatever the query names, and the maps of the cities go to the first batch
  with the maps of the viewport. A far map which no place of the query points at is
  searched only when the country maps among them have fewer than three exact results, complete ones without
  typos and with the whole house number, not "33" of "Main Street 33 50670" which has another postcode
  (the segments of a street are one; World, of the big places only, does not count), and only its complete
  results are taken: it has results for every word, which would take the time and the places of the near ones,
  and its partial ones would stand in for the whole query. The town "Marseillan" of a downloaded map far away,
  which World has not, is found so, before "Marseille" of World with a typo, and the cafe "Зерно" of a
  downloaded map far away before the town "Зерноград" of World, which the query names by a prefix. The order of
  search v2 emits the results of the near maps before the far maps are searched, and then the results of all the
  maps in place of them, in their order (`Ranker::EmitInOrder`: a batch has all the results of the query so
  far): the places of World with a typo of "Зерно" would take the whole list before the cafe otherwise. The
  results of the v1 index and the ones which the query has before the first batch, a coordinate or a postcode,
  stay apart from the batches. The v1 geocoder goes on to the far maps while the near ones give too few results
  (`PreRanker::ContinueSearch`). A query which has found something opens no far map after its deadline
  (`SearchParams::m_timeout`), stops the far maps which it has started, and the v1 geocoder searches no far map of
  the v1 index then: the processor ignores the deadline while its pre-ranker has nothing, and the results in the
  order of search v2 do not go through the pre-ranker, so the far maps ask the deadline themselves, and the shown
  results of the order are the found ones for the searches of the maps. A far map which the deadline stops adds
  nothing, the results of the ones which have finished go in. A client of the results takes a result by its index
  in the last list only (`SearchParams::m_onResults`): the second list is not the first one with more results at
  its end. The search of the visible
  map takes the maps which the viewport shows, and the results in the viewport only:
  the best results of a map are chosen among them. It shows a place of World once when the map of the
  viewport has the place too (`Result::IsEqualFeature`): both are searched.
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
the exact check. The joins compare the bounds of the blocks too (`PredictionIndex::IsIntersect`): a
place set has the bounds of its areas once for a join, and a POI is read for the POIs inside it only when
one of them is near its block (`PredictionIndex::GetMargin`).
It also cuts a street set of more than 500 candidates to the ones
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

The final rank of a result is the model only: a signal of the result times a weight which a fit
gives, no rule orders the results of a batch before or after it, and no weight is set by hand.
The transforms of the signals have fixed constants (the share of the viewport in the nearness
and its smallest scale, the scale of the admin level of a capital, the 15 words of a name part),
and which maps are searched and when their results are shown is not a matter of the rank, see
above. The model is linear
(`RankingSignals`, `ranking_signals.hpp`): the signals give its features (`kFeatures` of
`ranking_signals.cpp`, the weights in `kWeights`), and the final rank of a result
(`SearchResult::Item::m_relevance`) is their weighted sum, one for the results of a map and for
the ones of all the maps of a query. How the weights are fitted: `search/search_quality/ranking_v2/README.md`.
The v1 ranking structures know nothing of the signals:
`GeocoderV2` gives the ranker the ordered results, and the signals go to the debug info of a
result (`Result::GetV2RankingSignals`), which a build with the option `SEARCH_DBG_INFO` has only: the builds
with the tests have it, an application does not.

A match counts its errors by their kinds (`idset::Errors`), each a feature: the typos of the
names and the categories (`typos`), a place nearby, which holds the match by the geometry only while a
link tells it for sure (`nearby`), and the structural ones, an interpretation of a house number
(`structural`), 3 of them for a house which stands in for a missing number. A state
holds its places and streets by its boundary or the regions of its maps exactly: "springfield
il" is the city of Illinois, no place nearby. Of the matches of an ID with as many errors a set
keeps the one of fewer typos, then of fewer places nearby.

### Readings

A sample reads the query: every token is a name, a category, a place, a street, a house number
or a postcode of the result, or is left out. The tokens of a predicate go in a row, but a
postcode or a house number right after a place does not end the place: "Sunnehof 2, 8932
Mettmenstetten" is the house 2 of the farm Sunnehof of the village, a house without a street
whose address is its place. A postcode right after a state does not end the state either: the
country follows it in "Reston, VA 20190, USA". The signals of a reading:
- the shares of the query tokens which the reading takes for a category (`category_tokens`) and
  for the street of an address (`street_tokens`, `SearchResult::GetRoles`), the left out chars
  (`unconsumed`) and the errors. The share of the tokens of a name counts with what they name
  (`full_name`), the tokens of the places, of the house number and of the postcode by what they
  name and by the rank of the sample;
- the rank of the sample (`sample_rank`): the squares of the runs of one predicate over the
  square of the tokens, a place and its state in a row are one run. "name name name" reads
  more than "house street place", "street street name" more than "street name street";
- a house number next to its street, also with the left out words between them: "ленина дом 5" like "ленина 5"
  (`house_by_street`);
- the name tokens when all of them make whole category names of the query locales
  (`name_category`, `CategoryContext::GetWholeTokens`): "hotel" names the cafe "Hotel" and asks for hotels,
  while "place" is a part of "place of worship" only and names the cafe "Place", and "western
  province" or "al rawda school" are names with a category word. A street type is a word of the
  name of a street, though the roads have a category of such names ("street", "road", "avenue"):
  "avenue road" names the street "Avenue Road" (`SearchContext::GetCategoryTokens`).

A result keeps up to four distinct readings (`SearchResult::PreResult::m_matches`), each scored
by its own signals, and the one which scores more is the result with its parse. The others tell
which parts of the query the result takes, not its rank: a result of a reading which takes the
whole query is complete ("1-я Тверская-Ямская 1" is the street of the number of its name too),
and a reading of a partial one may stand in for a place, @see `GeocoderV2`.

### Names and addresses

A result is named in full (`full_name`) when the name tokens of its reading cover a whole name
of it: "tower london" names the pub "Tower" like "tower" does, while the place, the category or
a left out token of a query are not parts of a name. A full name counts by the share of the
query which it takes: "post balzers" is the office "Post Balzers" in full, a "Post" in Balzers
by a half. The words of the name tokens (their span, with the stop words before and between
them) begin a name or are it word for word (`name_start`): "Gässle" of "gässle",
not "Im Gässle"; "Heide Park Resort" of "heide park" and of "heide pa" while the query is typed.
A street type matches its synonyms in any word ("st" is "Street"), and an abbreviation is the word which it
stands for: "st wendel" is "Sankt Wendel" word for word. The words and
the numbers of a full name go in the order of the query: "tower london" names "Tower London" in
full, not "London Tower". The whole query of two tokens or more is a run of the words of a longer
name, while no name is the whole query and no category word tells the kind (`query_in_name`): "bad
neustadt" is in the name of the town "Bad Neustadt an der Saale", while "car wash" is in the name of every
"Car Wash ...". One token is no run: "ut" begins a word of every "Korea Utara". It is a word of a longer name
(`QueryInName::Word`), which counts for a POI within a walk only (`word_in_name`, by the walk nearness below):
"depot" is the post office "Mail Depot" 500 m away before the streets "Depot Street" of the towns around, which it
names without their street type, and "malabia" the subway station "Malabia - Osvaldo Pugliese" 2 km away before
the streets "Malabia" of the other suburbs, as the v1 ranking takes any match of the name of a POI within 5 km for a
full one. Far away a word of a name tells nothing, a street or a place is asked by its name (the river "Tisza" goes
before "Tisza Lajos körút" around the corner), and a name of the whole query goes first where both are near. A reading may take words of
the run for the places of the result, which they name in full: "bodyhit paris" begins the name "Bodyhit
Paris 5 Jussieu Electrostimulation" also when "paris" is the city of the branch, like it is for a branch
"Bodyhit" there, and the words of the run are the part of the name which the query has (`name_part`). So the
fame of a city does not sort its results by the names which have its name. An old name of a feature
matches the query, it names the feature neither in full nor by its start: "$1 Pizza" with the old name
"Subway" is no Subway. An alt name is a name of today: it names the feature in full or by its start like
its names, and a result which only an alt name names so has `alt_name`: "notre dame de paris" of the
cathedral "Cathédrale Notre-Dame de Paris". `matched_tokens` is the share of the query tokens which
match a name or the address of the result. A whole category word of the query tells the kind of a result
and matches no word of a name: the tap "Water tap" of "water tap" is a tap like the others. The category
words which a reading takes for the name with another word are words of the name, which has them without
typos: "hotel malher" has both words of "Grand Hôtel Malher", and "istanbul airport" both of "Istanbul
Airport Terminal Building". An article is no other word ("crémerie" of "la crémerie" is no word of the
restaurant "La Crèmerie"), though such a reading is a name, not one of category words (`name_category`): "la
boucherie" names the butcher "La Boucherie du Jour". And "poste" of "poste reuilly" is the post office, not a
typo of "Porte de Reuilly".

The names are matched in every language, and a name of a language which the user does not ask in
names a result like its other names: not the default name, the international or the English one,
nor a name of the languages of the device and of the input with their similar ones
(`SearchContext::m_userLangs`, `NameKind::Foreign`). When only such a name gives a signal of the
names (more matched tokens, a full name, a name start or the query in a name), the result has
`foreign_name`: "ut" of an English user finds "Korea Utara", the Indonesian name of North Korea,
and "Utvrda Wayne", the Croatian one of Fort Wayne. A result which its own names name as well has
none: "Sucre" has longer names in other languages.

Every name which a reading matches tells the part of it which the query has
(`SearchResult::GetNamePart`): its words which the tokens of its role match, with typos, of all its words (the stop
words, and the street types of a street, go with a name: "gässle" has the whole "Im Gässle", "ленина" the whole
"улица Ленина"), by the name of the feature with the biggest part. A name which the tokens begin word for word while
its word is typed has all of it: the other words are still to come ("heide park" of "Heide Park Resort"). The part
which the query has not is a feature of the names of the result (`name_part`: "park " has a third of
"Heide Park Resort") and of its category (`category_part`: "tap" a half of "Water Tap"): "b y" of a POI "A B" of the
category "X Y" has a half of both names, and the parts add up in the model. The places and the street of an
address count by their full names (`place_full`, `street_full`).
The places which hold a result are its holders by the links of the map, its parents and a unit
right after its seat which an address leaves out (`SearchContext::GetHolderPlaces`: "elmfield
municipality" is the town in its municipality), and the ones which the query names without the
links of the map to them (`SearchContext::ForEachQueryPlace`):
the states of World by their regions, the places of World which another map borrows by their areas,
whose names the World search reads for the other maps (`WorldPlaces::Borrowed`). A run of place
tokens is the name of a place result by the names which it has, the other tokens name a place which
holds it (`SearchResult::GetPlaceReading`): "kuzey lefkoşa" is the capital Lefkoşa in the borrowed
city Kuzey Lefkoşa. The place tokens of a result which name its
places in full (`place_full`) and the most of the populations and of the popularities of those
places (`place_population`, `place_popularity`): "szank beke" is "Béke utca" of Szank, the airports of
Istanbul are the ones of "istanbul airport". A token names a word of a place like the search finds
the place (`Tokenizer::GetNamingTokens`): with its typos, which are the errors of the match, so
"instanbul airport" is the same airports below a typo. A reading of a category in its places named in
full (`category_place`): "cafe лермонтов" of the cafes of the town Лермонтов, against the cafe
"Лермонтов" by the distances. The street of an address named in full (`street_full`) or without
its type when the query has none (`street_without_type`): "ленина 5" is the house of "улица
Ленина", "Landstrasse 8" not the one of "Alte Landstrasse". A street result is named in full
without its street types the same way, with a gap of its own (`name_without_type`): "santa fe" names
"Avenida Santa Fe" and "red lion" "Red Lion Street", near the streets and the POIs of the exact name,
while a name of numbers goes with its type ("14 Street" and "Street 14" are two streets), and so does an ordinal
("34th Avenue" and "34th Street"). The exact house number
(`house_number_exact`: "14" is not 14А, while a part of a building goes with the number or apart
from it, "48 к2" is "48к2") and the whole address (`address_full`): the number with
its street, or with its nearest place when the house has no street. "Dąbie 14" is the house 14
of the village Dąbie, and the tokens of the village match its address like the ones of a street
(`matched_tokens`). A house which stands in for a missing number tells how near it is by the gap between the numbers
(`house_near`, halved every 32 numbers) when the query names its street in full, and the number is among its left out
chars: it is no complete result, the far maps are still searched for the number, and a house with the number on a
street of the same name goes before it, if not in a town far away. A near house goes before the street, which is as
far as its middle, and a far one after it.

The whole query is in the string of a result which the user sees (`query_in_result`): every token of the query has a
word of its own, without typos, among the names of the result but the old ones, its house number, the names of its
street and the names of the places which hold it (its holders and the places of the query above). The category and
the postcode tokens of the reading are the kind and the postcode of the result, and a stop word, an article, a house
word or a letter needs no word, while a street type does: "29 avenue romain rolland" is not the house of "Rue Romain
Rolland". A place which holds the street of a result by the geometry only (`nearby`) is no word of it: "belgrano 800
moreno" is the house 800 of "General Manuel Belgrano" in Moreno or of "Moreno" in General Belgrano, not the one of
"Avenida Belgrano" in Avellaneda next to the neighbourhood "Barrio Mariano Moreno". The words of the names are the
ones which their match reads (`Tokenizer::AddExactWords`), the street and the places are read for the tokens which
the names do not have.

The category tokens of the query are a part of a name of the category of a POI
(`CategoryNameMatch`, `category_part`). A feature which serves another one or the street (a parking, an ATM, a stop, a
substation, `SearchContext::IsAuxiliary`) is `auxiliary` unless the query names a category or a
house number: the parking "Aldi" and the supermarket "Aldi". A minor way (steps, a footway, a
service road) goes with the kind of a POI.

### The feature and the distance

The kind (a POI, a street, a place: `kind`), the population (`population`), the popularity (`popularity`) and
the capital level of the feature: of a city and a state which the query names alike, they tell "New York",
"Istanbul" and "Moscow" the cities, "Florida" and "Ontario" the states. The popularity is the one of the map
(see `generator/search-v2/README.md`): New Delhi is more popular than Santa Fe of New Mexico. The size of a
place tells about it everywhere, the biggest Springfield of
"springfield" from far away. The capital of a unit tells about it near (`capital`, by the logarithmic nearness):
from far only its fame does, the popularity by the logarithm of the distance (`far_fame`), so Los Angeles is an
answer to "los angeles" from Zurich and the city Carrefour of Haiti is none to "carrefour" in Madrid.

The distance is one feature, the location bias of Photon and Pelias (`nearness`, `GetNearness`): 2^(-d / scale),
1 at the viewport and halved every scale away, the scale being the radius of the viewport (the half of its
diagonal) and 8 km at least, as Photon scales its bias by the zoom. Closer is better, the bookstore "Santa Fe" in
the viewport before the city Santa Fe 400 km away, while a far result is as far as any other: the cafe "Зерно" of
Minsk and the plaque "Зернов" of Grodno from Buenos Aires. The distance to the viewport center and the one to the
position of the user share it, 0.7 and 0.3 (`kViewportShare`). From a viewport of a whole city the streets of a
name in the towns around are about as near as the ones in its center.

What is within a walk has a nearness of its own (`GetWalkNearness`): the inverse square of the distance,
1 / (1 + (d / 5 km)^2), 1 at the viewport, a half 5 km away and a tenth 15 km away, by the viewport and the position
like the nearness. It does not scale with the viewport: a walk is as long at any zoom, and in the viewport of a whole
region the results of its center are no nearer than the others. Only `word_in_name` counts by it, the feature of the
POIs which the query names by a word of their name: a term of it for every result puts the pharmacy "Paris" around
the corner before the city, and the nearness with a shorter scale, of any shape, loses the queries which name a far
object of a zoomed out viewport. The distance of a result is the one to its center: the lake "Balaton" is 25 km
from its shore in Siófok, and the POIs "Balaton ..." of the town go before it.

What a result is apart from the query (`nearness`, `far_fame`, `population`, `popularity`, `capital`) counts by the
share of the query chars which its reading takes (`GetReadShare`: 1 - the left out chars / the chars of the words of
the query), like Pelias boosts by the distance and by the popularity the records of the whole phrase only. A number
of a query is the ref of some road around: such a road leaves "маркса" of "маркса 36" out, so it is near for a
quarter of the query and goes after the house 36 of a street of Marx of a far map, which the whole query names. A
reading of the whole query is not changed, and a street which stands in for an address without its house keeps
the most of its nearness: "тверская 100" leaves 3 chars of 11 out.

### The cut

Before the final rank the candidates of every type are cut to 16 times the asked count, to 256
at most while fewer results are asked, by their pre-score (`RankingSignals::GetPreScore`): the
weighted features which are known before the names are read (the errors, the left out chars,
the reading signals, the kind and the nearness to the pivot or to the places of the sample).
A candidate which the cut is going to drop gets its full name read when the weight of a full
name could keep it, a street without its street types too, so nearer candidates with the word of
a query in their longer names do not push it out. The name is asked for every kept reading of
the candidate, not for the one of the best pre-score only: the volcano "Эльбрус" of "гора
эльбрус" is a mountain of "Эльбрусский район" too, a reading without a name of the same
pre-score, and the nearer mountains of that district do not push it out. Up to 1024 names are
read for a type of a query since its best candidate last rose by more than the weight of a full
name (the count starts again then), the names of the feature itself and not its operator or
brand; a candidate whose readings have no name reads none and is not counted.
The kept candidates get their signals, and the best of them by the final rank are
the results of the map.

## Use

Load OM's classificator before constructing a context. Category search uses OM's
`CategoriesHolder` and translated synonyms from `categories.txt`, with postings
keyed by stable classificator indices. Like OM category search, a category is taken
in a name of the locales of the query only (English, the device language and the
input one) and includes its categorized subtypes; a typo is accepted like in OM
category search. Every word of a category name finds the category: the ranking tells a
part of a name from the whole one. An emoji with modifiers is the category of its first
codepoint; a letter is not ("e" of "e-Waste"). No separate v2 classifier or category
configuration is needed.

The index has the categories of the POIs only, and only the POI categories are
searched alone: "cafe", "bus stop", "toilet". A category of the places or the
streets ("city", "town", "island", "street", "square") finds nothing alone, unlike
v1. A category of the places qualifies a place of a name: "Santa Fe city" is the
city and not the cafe "Santa Fe". The join of a `CategorySet` keeps the places of
the set of its categories, which `MapPlaces` keeps in the record of a place (no index
has them). It is the set of the nearest token which names a place of the category,
the token before it first, and the join goes before the tokens of the places are
merged: "Multnomah County" of "Old Town, Portland, Multnomah County" is the county
which holds the neighbourhood, not a neighbourhood which is a county. The category is taken in a name of the query locales only, since a
category word of another language is a word of names ("ville" of "Hôtel de Ville").
A category of the streets is a street type of their names instead ("Santa Fe st",
`Settings::IsStreetType`): as a qualifier of any street it gives "Street 4 Lane 1 31"
the house of "Street 1 Lane 4". So is a name of a category of the streets: "herdecke hauptstraße" is the
Hauptstraße of the town, not the station "Herdecke" next to it.

`Settings` defines language-specific street aliases and priorities, stopwords,
ordinal and house-number rules. The tokenizer marks the Russian and Belarusian ordinals of street numbers itself
("1-й переулок", "1-ы завулак"), and such a number is no house number of the query. The English ordinal suffixes
(`ordinal_suffixes`) make the ordinal of a number: a number of the query names the streets of its ordinal too
("23 road" is "23rd Road" of Queens), an ordinal names the streets of its number ("67th avenue" is "67 Avenue"),
a token in process too, while the other form is a whole word of a street name without typos ("67th" names no
"670 Avenue"), and the signals of the names take a number and its ordinal for one word both
ways (`SettingsHandle::IsOrdinal`): "23 road" names "23rd Road" in full like "23rd road", and "129th street" names
"East 129 Street". A house number is no ordinal. The English ordinal words (`ordinal_words`) are their ordinals the
same way: "first street" names "1st Street" and "1 Street", "1st street" and "1 street" name "First Street". The Kazakh and Kyrgyz
street types are the Russian ones ("көшесі" is "улица"), like the matcher of the addresses takes them
(`SettingsHandle::IsSameStreetWord`).
A route of the US has several names: the house "4416 State Rd 1" is at "East Dupont Road" of the ref "SR 1", the houses of
"State Route 19" of New York at "State Highway 19" and at nameless roads of the ref "NY 19". A query which names a route by
the words of its system, a type of a road and a number ("state rd 1", "county route 55", "u.s. hwy 22",
`Tokenizer::GetRoute`) takes the roads which the index keeps under the key of the route, "#sr1", with the streets which have
the words in their names. Only a reading with all these words as a street does (`StreetSet::JoinRoute`): "state street 1"
and "state 1" get no road of a route, and "state road 33" keeps its other reading, the house 33 of "State Road", after the
roads of the route. A route without the word of its system, "route 9", "hwy 12 north", is of any of them: the query
takes the roads of the key of the number alone, "#rt9", which the index of a map of the US has for the roads of every
system: the houses of "Route 9" of New York are at "US 9" and at "NY 9". A road names a route with the word of its
system only: "road 5" is a street. The signals of the names take the words of the query for
a name of such a road, with the directions next to them: "us highway 1 south" is the road "US 1". The viewport does not
cut the roads of a route up to `StreetSet::kMaxCount`: the houses of the query may be at any of them.

Generic `query_synonyms` cover name abbreviations (for example, `st` expands to
`saint`, `sankt` and `sint`, `dr` to `doctor`, and `св` to several forms of `святой`), and back where the name
may have the abbreviation: "sankt moritz" is "St. Moritz", a place or a POI. A street name has "St." as its street
type and not as a word, so "sankt wendeler straße" does not find "St. Wendeler Straße", while "st johann straße" finds
"Sankt-Johann-Straße". The abbreviations of two parts
are the ones of the v1 search (`PreprocessBeforeTokenization`): "м-н" is "микрорайон", "пр-т" is
"проспект", one token of the normalized word. Street types reuse
`street_synonyms`, which has the main types of a language together: a street of a type which is not there goes
after the one of the same name and a type which is. Ambiguous abbreviations use `street_query_synonyms`, which
accepts one or several expansions without changing indexed keys. A word in process takes the
keys of the types which it starts and which no prefix of it finds (`SettingsHandle::GetStreetSynonyms`):
"276 Қапал көш" is at "Қапал көшесі", which the index has as "улица", and "1415 Ocean pk" at "Ocean Parkway". It does
with the words of a street name only (`StreetSet::IntersectTypeStreets`): "да" is the start of "улица Данилова" and not
all the avenues ("даңғылы"), while "hwy", which starts no name, is all the highways. Direction
rules remain in `direction_aliases`. Russian, Belarusian and Ukrainian forms
belong to their own language settings.

POI, locality and street name queries retain the original token and expand exact
name abbreviations, including the final prefix token, to whole words: "saint" in process is "St", not a start of
"Station". The signals of the names take a word
for the abbreviation of the query which stands for it too (`Tokenizer::MatchToken`): "ntra sra
de asuncion" has four words of "Barrio Nuestra Señora de la Asunción". Generic query-only rules
do not change stored names or street keys. Abbreviations with name expansions
survive stopword removal, and so do the stopwords of a name or a query which has
nothing else (the town "Die"). A Latin letter which is a stop word names a lettered
street: a name of such letters with street types and directions only keeps them
("Avenue D", "M Street NW"), and a query keeps such a letter next to a street type
or a direction as an optional token, which a sample leaves out for free ("avenue d
5" is a house of Avenue D, "place d italie" is "Place d'Italie"). A stop word which is a direction alias, "s" of
"south", stays as such a token where an address has its direction, at the start of a query or after a number ("s
fairfax st", "100 s fairfax st"), not after a word ("joe s pizza"). A direction alias of a query is the words of its
direction in a name, like in the lookup of the streets: "s fairfax st" names South Fairfax Street in full, not North
Fairfax Street. Normalization and street-key construction reuse OM
helpers, while `Settings` defines the query vocabulary. A unit word (`unit_words`: "apt", "suite", "whg")
after the first token goes away with its number of up to four chars, like the stop words: "730 Howard St Apt
4" is the house 730, while "Apt 84400" keeps the town Apt and its postcode. It goes before the house too, "Apt
5/120 Collins St", and with a letter when the query has a house, "200 Broadway Apt B". A "unit" is a building
as well: "Unit 1 Leigh Place" is the house "Unit 1" (336 such numbers in London) and "Leigh Place 1 Unit 3" is
a part of the house 1, so it is an apartment of a house number apart from it only: "200 Broadway Unit 5". A
house word (`house_words`: "дом", "д") announces the house number of the next token: a sample may leave it
out, and it is no left out word of a reading with that house number. "19 квартал, дом 2" is the house 2 of the
quarter, not a POI "Дом ...".

A house number of the query takes up to 3 tokens, which go together where a digit meets a letter: "48 к2" is
the house "48к2", "12 3" is not "123". The last numbers of them may be an apartment or a postcode: without the house
"3960 202" the query finds "3960" with 2 errors, and "11 с3" goes before "11" for "11 с3 202" (`hn::kPartMatch`). A
letter is not left out, "21а" is not "21", nor is a number of one or two digits next to one, which may be a building:
"339Б" is not "339Б с1". A building part word starts the number of the next token and does not
count among its tokens: "корпус 339Б строение 1" and "к339Б с1" are the houses of Zelenograd, which are numbered
by the корпус. A sample whose house number does not parse is dropped: it matches nothing. The range of a house
has the numbers of its parity between its ends with an error ("12-16" has 14, a dash of any kind), a list its
numbers ("12;16"), an interpolation line the numbers of its kind between its ends. A range and a line hold a plain
number of the query only, not a dashed one: "10-02" is not the house 10 of them (`QueryParse::CanBeInRange`). Queens
numbers its houses by the blocks of its cross streets, and Hawaii by the districts of an island: "14-33" is the house
33 of the block 14, "94-1024" the house 1024 of the district 94 of Oahu, never a range (`hn::IsBlockNumbered`).
A number which a street has not has the houses of its nearest lower and higher numbers for it (`HouseNeighbours`):
"1234 main street" are the houses 1232 and 1236 of Main Street, and the street itself. They are the ones of all the
segments of the street in its city, town or village (`SearchContext::GetAddressStreet`), of the streets of the fewest
errors; a house with the number, a range or an interpolation line of it leaves none, by its address: a parking machine
"10" near the avenue, which states no street, does not tell that the avenue has a house 10.
A number of the other side of the street is 4 numbers farther than it is (`hn::Gap`, `QueryParse::GetGap`): 129 and
133 go before 130 for a missing 131. "84-07" has the houses of the block 84 first, "16 к2" the other buildings of the
house 16, which have no sides: "16 к1" and "16 к3" are both next to it. A range has both its ends, by a dash of any
kind.
The numbers go by the hundreds of the blocks in the Americas (a house 76 to 100 numbers away is 45 to 145 m away in the
median) and one by one in most of the world (150 to 890 m), so the distance limits them, not the numbers: the two
houses give the point of the missing one between them (`hn::GetMissingPoint`), and a house over 300 m from it stands in
for nothing. This point is 1 to 32 m from the house itself in the median of 18 cities of the maps of 261221, the
nearest of the two houses is 6 to 56 m from it: it may become the approximate point of an address. Houses over 5 km
from each other are of two streets of the name in one city, with no point between them: such a house, like the one
without a house on the other side of the number, is up to a half of the number away, 30 at least
(`QueryParse::GetMaxGap`): 24 is not next to 60.
A house without the building of the query is not the building (`QueryParse::m_hasBuilding`): "16 к2" gives "16" and its
buildings "16 к1" and "16 к3", but no house 18, and "16" alone where the street numbers no buildings of it. "3960 202"
is the house 3960 of an apartment or a postcode: only a word tells a building, also the "к" of "16 к 2". A letter apart
from the number is the one of the house at the end of a query and the one of the building before another number, a stop
word too, and no reading leaves it out for free (`Tokenizer::IsHouseLetter`): "10 а" is the house "10а" and not "10",
like "10а" is, while "10 в Москве" is the house 10. A letter in process may be the start of a word.
The reading of a stand-in leaves the number out, and it takes the rest of the query: "2 main street" is none of "84-08
main street". A map gives the ones of its best street only and `GeocoderV2` the ones of the best map, two houses at
most, and none after a complete result but the house without the building: the number is on another street of the name
then, or it is no house number, "3" of "street 8 lane 3". The description of such a result tells that it is a nearby
house number (`search::Result::IsNearbyHouse`). Such a house around the street is no such result: "Avinguda de Peris i
Valero 10 Valencia" gives the machine, the house 23C of the lowest number and the avenue. The street itself stays next
to them.
A place without the number has them too, by the houses which state that place itself: the numbers of a village
without streets go along its road (a house is 25 to 54 m from the nearer one in the median in Slovakia, Belarus,
Austria and Poland, 133 m in Moravia, and 230 to 490 m from the center of its village).
A house which has a place and no street, like a house whose address names its street another way than the map,
is the house of a street of the query within 100 m (`StreetsAround::kHouseRadiusM`) with the error of a place
nearby: "9 rue du 8 mai 1945 l'haÿ-les-roses" is the house of "Rue du Huit Mai 1945". A place and a house number
without a street are a house which states the place itself (`SearchContextFull::GetPoiPlace`): a house without a
street, or a house of a street by its `addr:place`, "Brno Štýřice 54" of the conscription number of the city part. A
house of a street is the house of its street only: "20 new york" is no house 20 of every street of the city.
The houses of a street are the ones of the cells of the index around it within the lookup radius of the map
(`m_streetLookupRadiusM`: 200 m, 100 m in the US) and the ones which state it farther away, which the index lists
(`.c_street_far_poi`, `SearchContextFull::ForEachFarPoi`): "Selja tee 20" of a farm 1 km from its road. So are the
houses of a place: the ones in its area, the rect of its boundary or the circle of its population, and the ones which
state it out of the area (`.c_place_far_poi`): "Midside 84" of a house 3 km from its hamlet.
A POI which a street or a place of the query locates takes the house number of the building at it: a building
within 10 m (`kSamePlaceMeters`), by the bounds of the prediction index first. "Gewerbepark A 1" gives the POIs
of the house 1 of the park, not the ones of its houses 5, 7a and 13.

Postcode candidates stay in separate POI, street and place buckets. The index
has the tokens of a postcode joined from the first one, and a query token takes
the postcodes which start with it and the ones which the two tokens before it
start ("KT1 2AB"): the tokens of a postcode go in a row, and the tokens of
different postcodes of one holder make no postcode. Prefix
candidate limits count the normalized candidates across all three buckets: over the limit a token in
process keeps the postcode of its whole token only, whatever its size. No limit tells a whole postcode from too
many completions: one US ZIP has up to 114 thousand holders (85032), "7501" has 122 thousand of 20 postcodes of Paris.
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
a name or by a type of a category of the token. Its match is a parse of the tokens of
search v2 (the ones of its names and of its categories), which gives the signals of the
final rank by the rules of an indexed POI: the full name, the name start, the category of
the whole query, the part of a category name, the auxiliary type. The feature is a result when every
token takes it, is of its address or is of a place of World which holds it ("wifi bar quahog",
"compass harbour road", "compass 12345"), in the viewport for the search of the visible map. Its
address is its postcode and a street (`EditedQuery::MatchAddress`): the street which the editor keeps
for it or a street of the map around it, within the radius of the street of an indexed POI without an
address (`m_streetLookupRadiusM`); a street of the map wins a tie, the results know it by its id. A
candidate which the index gives by the names, the types or the postcode of a feature before its edit is dropped,
and one which the tokens still name stays with its streets and places.

The edits are searched in a relaxed way, until a map generated after them has them. A token of a name
or of a category has to take an edited feature, so the new address alone does not find it. The house
number of a house is read from the feature, so an edited one is found; its street and its place are the
links of the index: a house which the editor has moved to another street comes by the street which it
had, and its result shows the address of the editor. A feature of the editor is joined with no place of
its map by the new data, and the kept places of a map have the edits of their first query, see "Search
of a map by its index".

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
the sample which gives the final rank of the item, `PredicateT::COUNT` for a token the sample
left out. Results remain owned by the
search object. The container header uses
the `OMS` signature and format version 1. Prediction sections use the container
format without separate version fields. The metadata stores the feature count of
the MWM. The index is generated with `generator/search-v2`.

### Reverse geocoding

`GetNearestAddress()` (`reverse_geocoder.hpp`) gives the address of a point in a map: the
nearest house within the radius, a POI with a house number or an interpolation line, else
the nearest street with a name (a way which only an old or an alternative name has is not
named in an address), with the places of the address like the ones of a result
(`GetParentPlaces`), and without both the places of the boundaries around the point. The
houses are looked up within 50 m first. A house goes before a line which is not 1 m nearer:
the line passes by the houses which it stands for. A line gives its range "low:high" and the
point of the line nearest to the point.

A house is an address with its street, or with its place for a street: a village ("Lednice,
123"), a part of a settlement, a farm, an island. A house without a street whose place is an
administrative division (a country, a state, a region, a county: an `addr:city` which resolved
to a county) is no address: the answer is the next house or the nearest street.

When the places of the address hold no city, town or village, the address gets the settlement
around the point (`GetSettlementAround()`, `NearestAddress::m_aroundPlace`): a settlement mapped
as a point is no link of the streets which no polygon of it holds. Its area is the one of a
place nearby of a query, its boundary, else the square of the radius of its population around
its point. Of several settlements it is the one which holds the point deepest by the distance
relative to the radius; the ones within 12 km of the point are looked up first, the biggest
cities farther. It goes after the parts of a city and the place which a house without a street
has for the street, before the divisions.

`search::ReverseGeocoderV2` (`libs/search/reverse_geocoder_v2.hpp`) takes the nearest address
of the maps around the point, a house of any map before a street, and names it like the
address of a result of the search (`Ranker::ResolveAddress`, the same `GetPlaceNames()`): the
street and the number (the number first in a map of the US-like addresses), the postcode, the
places from the nearest one and the region of the map by `CountryInfoGetter`. A house without
a street has its place for the street. The settlement around the point is told by
`Address::Place::m_aroundPoint`. The number of a line is its range "1701-1799", and a
list of three or more numbers in a row is one range too, "854-866" of "854;856;...;866", like in the address
of a result (`house_numbers::FormatHouseNumber`). The address keeps every place with its type
(`m_placeFeatures`), also the ones which the text leaves out by their names: the city of New York in the
state of New York. `m_regionId` is the key of the region in countries-strings and `countries_meta.txt`: the
map, or `US_District of Columbia`, which no map has. The map `US_Maryland_and_DC` holds the district and the
west of Maryland: an address within the corners of the district, whose sides with Maryland are straight, has
the district for the region instead of Maryland, like a result of the search (`RegionInfoGetter::GetRegionId`).

## Possible shared encoding improvements

- Native area streets use their existing triangle geometry. Neighborhood discovery
  currently covers their bounding rectangle; native triangle coverings could reduce
  false-positive candidates for large or concave squares without another encoding.

Regression tests are in `search_v2_tests` and the existing indexer suite. The tests
over generated maps are in `generator/search-v2/tests`, see
`generator/search-v2/README.md`.
