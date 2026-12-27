#pragma once

enum ConceptClass { CC_OTHER = 0, CC_TOY = 1, CC_FOOD_KIND = 2, CC_FOOD_FLAVOR = 3, CC_FORMAT = 4, CC_FOOD_PAIR = 5 };
enum TripClass    { TRIP_NONE = 0, TRIP_TOY = 1, TRIP_FOOD = 2 };

#define CC_TABLE_MAX 256
#define CC_MAX_KINDS 16
#define CC_MAX_MORE_FORMATS 4

struct ConceptRange { int lo, hi; };

struct ConceptEnv {
	int          conceptCount;
	int          futureFirst;
	ConceptRange stockToys;
	ConceptRange stockFoods;
	ConceptRange flavors;
	ConceptRange formats;
	ConceptRange newToys;
	ConceptRange newFoods;
	int          flavorCount;
	bool         pairsOn;
	ConceptRange pairs;
	int          kindFormat[CC_MAX_KINDS];
	int          kindFlavor[CC_MAX_KINDS];
	int          moreFormatCount;
	int          moreFormat[CC_MAX_MORE_FORMATS];
	ConceptRange morePairs;
	void       (*log)(const char *fmt, ...);
};

bool concept_class_install(const ConceptEnv &env, char *why, unsigned whyCap);
bool concept_class_ready(void);
void concept_class_reset(void);

ConceptClass concept_class(int c);
bool concept_is_toy(int c);
bool concept_is_food_kind(int c);
bool concept_is_flavor(int c);
bool concept_is_format(int c);
bool concept_is_pair(int c);
bool concept_is_food(int c);
bool concept_craveable(int c);
TripClass concept_trip(int c);
bool concept_range_is(ConceptClass what, int first, int last);

int concept_food_slot(int c);

int concept_flavor_index(int c);
int concept_of_flavor_index(int i);

bool concept_pairs_on(void);
int  concept_format_count(void);
int  concept_format_index(int c);
int  concept_pair(int flavorIndex, int formatIndex);
int  concept_pair_flavor(int c);
int  concept_pair_format(int c);
int  concept_kind_format(int kind);
int  concept_kind_flavor(int kind);
int  concept_food_upgrade(int c);
bool concept_food_satisfies(int want, int kind, int flavorIndex);

bool concept_live_set(const int *list, unsigned n, char *why, unsigned whyCap);
void concept_live_all(void);
bool concept_gate_on(void);
unsigned concept_live_count(void);
bool concept_toy_live(int c);
void concept_live_foods(const int *list, unsigned n);
bool concept_food_live(int c);
bool concept_our_food_usable(int c);

unsigned concept_toys(int *out, unsigned cap, bool liveOnly);
unsigned concept_foods(int *out, unsigned cap);
