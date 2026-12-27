#pragma once

struct GoalNeed {
	const char *name;
	signed char motor, grasp, speech;
	signed char trip;
	signed char put;
};
#define GOALNEEDS_MAX   128u
#define GOALNEEDS_NAME  48u

const GoalNeed *goalneeds_table(unsigned *n);
bool goalneeds_set(const char *changes, char *why, unsigned cap);
const GoalNeed *goalneeds_for(const char *name);
const char *goalneeds_name(unsigned i);

const char *goalneeds_lacks(const GoalNeed *g, int motor, int grasp, int speech, bool put);
