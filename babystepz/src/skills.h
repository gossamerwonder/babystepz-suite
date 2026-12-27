#pragma once
#include "tastestore.h"

enum { SK_HEAD = 0, SK_ROLL, SK_SIT, SK_PUSH, SK_CHAIN,
       SK_TOUCH = SK_CHAIN, SK_HOLD, SK_COUNTS };
#define SKILLS_BLOCK_BYTES  36u
#define SKILLS_ALLELES      3u
#define SKILLS_FIRST        (TS_SPARE + 0u)
#define SKILLS_FORMAT       1
#define SKILLS_NOT_LEFT     0xFFFFu
#define SKILLS_MAX_COUNT    250u
#define SKILLS_DEFAULT_TRIES 12
#define SKILLS_PLACE_AGE    3
#define SKILLS_STEADY_DROP_PCT 20

struct SkillBlock {
	unsigned char  motor, grasp, learnt, count[SK_COUNTS], flags;
	unsigned short leftAge;
};
enum SkState { SKB_ABSENT = 0, SKB_PRESENT, SKB_DAMAGED };
void    sk_encode(const SkillBlock &b, unsigned char out[SKILLS_BLOCK_BYTES]);
SkState sk_decode(const unsigned char in[SKILLS_BLOCK_BYTES], SkillBlock *out);

struct SkillsEnv {
	int          tries;
	int          placeAge;
	unsigned     slotGetStage, slotSetStage;
	int          skillMotor, skillSpeech, skillGrasp;
	unsigned     offInfo, offAge, offGuid;
	TaSpan     (*spanRead)(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock);
	bool       (*spanWrite)(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in);
	bool       (*access)(void);
	unsigned   (*now)(void);
	void       (*log)(const char *fmt, ...);
	void       (*note)(const char *fmt, ...);
};

struct SkillsStats {
	unsigned babies, records, placed, memOnly, unready;
	unsigned tries[SK_COUNTS], learnt[SK_CHAIN];
	unsigned graspUp, left, writes, writeBad, reloads, setFailed, faults;
};

bool skills_install(const SkillsEnv &env, char *why, unsigned cap);
void skills_parts(unsigned parts);
unsigned skills_parts_now(void);

int  skills_motor(void *baby);
int  skills_grasp(void *baby);
int  skills_speech(void *baby);
bool skills_infant(void *baby);
bool skills_has(void *baby, int what);
int  skills_next(void *baby);
int  skills_tries(void *baby, int what);
int  skills_chance(void *baby, int what);
int  skills_practise(void *baby, int what);
bool skills_ready(void *baby);
bool skills_leave(void *baby);
int  skills_left_age(void *baby);
void skills_tick(void *baby);
const char *skills_text(int what);

struct SkillsUse {
	int  (*motor)(void *baby);
	int  (*grasp)(void *baby);
	int  (*speech)(void *baby);
	bool (*has)(void *baby, int what);
	int  (*next)(void *baby);
	int  (*tries)(void *baby, int what);
	int  (*chance)(void *baby, int what);
	int  (*practise)(void *baby, int what);
	bool (*ready)(void *baby);
	bool (*leave)(void *baby);
};
SkillsUse skills_use(void);

bool skills_live(void);
void skills_stats(SkillsStats *out);
void skills_summary(char *out, unsigned cap);
void skills_remove(void);
