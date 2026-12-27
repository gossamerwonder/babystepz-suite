#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "behreg.h"

typedef void *(__fastcall *FnThis)(void *self, void *edx);
typedef void *(__fastcall *FnGoalCtor)(void *self, void *edx, int classId, const char *name, int trainable, unsigned caller);
typedef void *(__fastcall *FnPlanCtor)(void *self, void *edx, int classId, const char *name, unsigned caller);

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))
#define MAX_ENTRIES   32u
#define SCAN_MAX      600

struct Entry {
	bool          goal;
	int           idx;
	int           classId;
	unsigned      caller;
	bool          trainable;
	char         *name;
	void         *proto;
	void        **vt;
	int           cls;
};

static BehregEnv g_env;
static bool      g_inited;
static void    **g_goalVt, **g_planVt;
static Entry     g_ent[MAX_ENTRIES];
static unsigned  g_nEnt, g_nGoals, g_nPlans;

#define MAX_CLASSES   8u
static bool      g_envSet;
static void    **g_clsGoalVt[MAX_CLASSES], **g_clsPlanVt[MAX_CLASSES];
static unsigned  g_nCls;

static void say(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (!why || !cap) return;
	va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap);
	why[cap - 1] = 0;
}

static bool can_read(const void *p, unsigned n)
{
	if (!p) return false;
	return g_env.readable ? g_env.readable(p, n) : true;
}

static void *heap_alloc(unsigned n)
{
	return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n ? n : 1u);
}

static void *__fastcall goal_clone(void *self, void *edx)
{
	void **vt = *(void ***)self;
	void *o = ((FnThis)g_env.goalClone)(self, 0);
	if (o) *(void ***)o = vt;
	return o;
}

static void *__fastcall plan_clone(void *self, void *edx)
{
	void **vt = *(void ***)self;
	void *o = ((FnThis)g_env.planClone)(self, 0);
	if (o) *(void ***)o = vt;
	return o;
}

static bool copy_table(void **dst, void **base, unsigned slots, bool *fault)
{
	unsigned i;
	*fault = false;
	__try { for (i = 0; i < slots; i++) dst[i] = base[i]; }
	__except (EXCEPTION_EXECUTE_HANDLER) { *fault = true; return false; }
	return true;
}

static bool check_env(const BehregEnv &env, char *why, unsigned cap)
{
	const BehregLayout &l = env.lay;
	if (!env.registerGoal || !env.registerPlan || !env.getGoal || !env.getPlan || !env.goalCount || !env.planCount || !env.goalCtor || !env.planCtor ||
	    !env.goalClone || !env.planClone || !env.goalBaseVtable || !env.planBaseVtable) {
		say(why, cap, "incomplete environment: a registry function, a constructor, a Clone or a base table is missing"); return false;
	}
	if (!l.goalSize || l.goalSize > 0x100u || !l.planSize || l.planSize > 0x100u ||
	    l.goalOffTrain >= l.goalSize || l.goalOffName + 4 > l.goalSize || l.goalOffIndex + 4 > l.goalSize || l.goalOffCaller + 4 > l.goalSize || l.goalOffClass + 2 > l.goalSize ||
	    l.planOffName + 4 > l.planSize || l.planOffIndex + 4 > l.planSize || l.planOffCaller + 4 > l.planSize || l.planOffClass + 4 > l.planSize) {
		say(why, cap, "an object layout is out of range (goal size 0x%X, plan size 0x%X)", l.goalSize, l.planSize); return false;
	}
	if (l.goalSlots < 4 || l.goalSlots > 16 || l.planSlots < 4 || l.planSlots > 16 || l.goalSlotExecute >= l.goalSlots || l.goalSlotClone >= l.goalSlots ||
	    l.planSlotExecute >= l.planSlots || l.planSlotClone >= l.planSlots || l.goalSlotExecute == l.goalSlotClone || l.planSlotExecute == l.planSlotClone || l.goalSlotExecute == 0 ||
	    l.goalSlotClone == 0 || l.planSlotExecute == 0 || l.planSlotClone == 0) {
		say(why, cap, "a table layout is out of range (goal %u slots, execute %u, clone %u; plan %u slots, execute %u, clone %u; slot 0 is the destructor and stays the engine's)",
		    l.goalSlots, l.goalSlotExecute, l.goalSlotClone, l.planSlots, l.planSlotExecute, l.planSlotClone);
		return false;
	}
	if (env.readable && (!env.readable(env.goalBaseVtable, l.goalSlots * 4u) || !env.readable(env.planBaseVtable, l.planSlots * 4u))) {
		say(why, cap, "a base class's table cannot be read"); return false;
	}
	return true;
}

static bool make_tables(void *goalExecute, void *planExecute, void *goalFilter, void ***gvOut, void ***pvOut, char *why, unsigned cap)
{
	const BehregLayout &l = g_env.lay; unsigned i; bool fault = false; void **gv, **pv;
	if (!goalExecute || !planExecute) { say(why, cap, "incomplete environment: an Execute is missing"); return false; }
	if (goalFilter && (l.goalSlotFilter == 0 || l.goalSlotFilter >= l.goalSlots || l.goalSlotFilter == l.goalSlotExecute || l.goalSlotFilter == l.goalSlotClone)) {
		say(why, cap, "the Filter slot %u is out of range (goal %u slots, execute %u, clone %u; slot 0 is the destructor)", l.goalSlotFilter, l.goalSlots, l.goalSlotExecute, l.goalSlotClone);
		return false;
	}
	gv = (void **)heap_alloc(l.goalSlots * 4u); pv = (void **)heap_alloc(l.planSlots * 4u);
	if (!gv || !pv) { say(why, cap, "out of memory for the two tables"); return false; }
	if (!copy_table(gv, g_env.goalBaseVtable, l.goalSlots, &fault) || !copy_table(pv, g_env.planBaseVtable, l.planSlots, &fault)) {
		say(why, cap, "a base class's table could not be copied (a fault reading it)"); return false;
	}
	for (i = 0; i < l.goalSlots; i++) if (!gv[i]) { say(why, cap, "the goal base table has an empty slot %u", i); return false; }
	for (i = 0; i < l.planSlots; i++) if (!pv[i]) { say(why, cap, "the plan base table has an empty slot %u", i); return false; }
	gv[l.goalSlotExecute] = goalExecute; gv[l.goalSlotClone] = (void *)goal_clone;
	if (goalFilter) gv[l.goalSlotFilter] = goalFilter;
	pv[l.planSlotExecute] = planExecute; pv[l.planSlotClone] = (void *)plan_clone;
	*gvOut = gv; *pvOut = pv;
	return true;
}

bool behreg_env(const BehregEnv &env, char *why, unsigned cap)
{
	if (g_envSet) return true;
	if (!check_env(env, why, cap)) return false;
	g_env = env; g_envSet = true; g_nCls = 1;
	g_nEnt = g_nGoals = g_nPlans = 0; memset(g_ent, 0, sizeof(g_ent));
	return true;
}

int behreg_class(void *goalExecute, void *planExecute, void *goalFilter, char *why, unsigned cap)
{
	void **gv = NULL, **pv = NULL;
	if (!g_envSet) { say(why, cap, "the registration module has no environment (behreg_env or behreg_init first)"); return -1; }
	if (g_nCls >= MAX_CLASSES) { say(why, cap, "at most %u classes", MAX_CLASSES - 1u); return -1; }
	if (!make_tables(goalExecute, planExecute, goalFilter, &gv, &pv, why, cap)) return -1;
	g_clsGoalVt[g_nCls] = gv; g_clsPlanVt[g_nCls] = pv;
	return (int)g_nCls++;
}

bool behreg_init(const BehregEnv &env, void *goalExecute, void *planExecute, char *why, unsigned cap, void *goalFilter)
{
	if (g_inited) { say(why, cap, "the registration module is already built"); return false; }
	if (!goalExecute || !planExecute) { say(why, cap, "incomplete environment: a registry function, a constructor, a Clone, a base table or an Execute is missing"); return false; }
	if (!check_env(env, why, cap)) return false;
	bool fresh = !g_envSet;
	if (fresh) {
		g_env = env; g_envSet = true; g_nCls = 1;
		g_nEnt = g_nGoals = g_nPlans = 0; memset(g_ent, 0, sizeof(g_ent));
	}
	if (!make_tables(goalExecute, planExecute, goalFilter, &g_goalVt, &g_planVt, why, cap)) { g_goalVt = g_planVt = NULL; if (fresh) g_envSet = false; return false; }
	g_clsGoalVt[0] = g_goalVt; g_clsPlanVt[0] = g_planVt; g_inited = true;
	return true;
}

static int find_same_goal(int classId, unsigned caller)
{
	int n, i;
	__try {
		n = g_env.goalCount();
		if (n > SCAN_MAX) n = SCAN_MAX;
		for (i = 0; i < n; i++) {
			const char *o = (const char *)g_env.getGoal(i);
			if (o && can_read(o, g_env.lay.goalSize) && AT(o, g_env.lay.goalOffCaller, unsigned) == caller && (short)AT(o, g_env.lay.goalOffClass, short) == (short)classId) return i;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
	return -1;
}

static bool build_proto(bool goal, void *obj, int classId, const char *name, bool trainable, unsigned caller, void **vt)
{
	__try {
		if (goal) ((FnGoalCtor)g_env.goalCtor)(obj, 0, classId, name, trainable ? 1 : 0, caller);
		else      ((FnPlanCtor)g_env.planCtor)(obj, 0, classId, name, caller);
		*(void ***)obj = vt;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	return true;
}

static bool call_register(bool goal, const void *proto, int *idx)
{
	__try { *idx = goal ? g_env.registerGoal(proto, NULL) : g_env.registerPlan(proto, NULL); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	return true;
}

static bool entry_ok(const Entry &e, char *why, unsigned cap)
{
	const BehregLayout &l = g_env.lay; const char *o, *nm; int n; unsigned size = e.goal ? l.goalSize : l.planSize;
	__try {
		n = e.goal ? g_env.goalCount() : g_env.planCount();
		if (e.idx < 0 || e.idx >= n) { say(why, cap, "the registry holds %d %ss now and %s %d is not among them", n, e.goal ? "goal" : "plan", e.goal ? "goal" : "plan", e.idx); return false; }
		o = (const char *)(e.goal ? g_env.getGoal(e.idx) : g_env.getPlan(e.idx));
		if (!o || !can_read(o, size)) { say(why, cap, "%s %d (%s) cannot be read from the registry", e.goal ? "goal" : "plan", e.idx, e.name); return false; }
		if (*(void ***)o != e.vt) { say(why, cap, "%s %d (%s) no longer carries our table (it is %08X)", e.goal ? "goal" : "plan", e.idx, e.name, (unsigned)(size_t)*(void **)o); return false; }
		nm = AT(o, e.goal ? l.goalOffName : l.planOffName, const char *);
		if (!nm || !can_read(nm, (unsigned)strlen(e.name) + 1u) || strcmp(nm, e.name)) { say(why, cap, "%s %d no longer has the name %s", e.goal ? "goal" : "plan", e.idx, e.name); return false; }
		if (AT(o, e.goal ? l.goalOffIndex : l.planOffIndex, int) != e.idx) { say(why, cap, "%s %s says its own index is %d, not %d", e.goal ? "goal" : "plan", e.name, AT(o, e.goal ? l.goalOffIndex : l.planOffIndex, int), e.idx); return false; }
		if (AT(o, e.goal ? l.goalOffCaller : l.planOffCaller, unsigned) != e.caller) { say(why, cap, "%s %s has caller id %08X, not %08X", e.goal ? "goal" : "plan", e.name, AT(o, e.goal ? l.goalOffCaller : l.planOffCaller, unsigned), e.caller); return false; }
		if (e.goal) {
			if ((short)AT(o, l.goalOffClass, short) != (short)e.classId) { say(why, cap, "goal %s has class id %04X, not %04X", e.name, (unsigned)(unsigned short)AT(o, l.goalOffClass, short), (unsigned)(unsigned short)e.classId); return false; }
			if ((AT(o, l.goalOffTrain, unsigned char) != 0) != e.trainable) { say(why, cap, "goal %s has its trainable byte %u, not %u", e.name, (unsigned)AT(o, l.goalOffTrain, unsigned char), e.trainable ? 1u : 0u); return false; }
		} else if (AT(o, l.planOffClass, int) != e.classId) { say(why, cap, "plan %s has class id %d, not %d", e.name, AT(o, l.planOffClass, int), e.classId); return false; }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { say(why, cap, "a fault reading %s %d (%s) from the registry", e.goal ? "goal" : "plan", e.idx, e.name); return false; }
	return true;
}

static int add(int cls, bool goal, const char *name, int classId, unsigned caller, bool trainable, char *why, unsigned cap)
{
	Entry *e; char *nm; void *obj; int before, idx = -1, same; unsigned size, len; void **vt;
	if (cls == 0 ? !g_inited : (cls < 0 || (unsigned)cls >= g_nCls || !g_envSet)) {
		if (cls == 0) say(why, cap, "the registration module is not built"); else say(why, cap, "class %d was not built here", cls);
		return -1;
	}
	vt = goal ? g_clsGoalVt[cls] : g_clsPlanVt[cls];
	if (!name || !name[0]) { say(why, cap, "no name given"); return -1; }
	if (g_nEnt >= MAX_ENTRIES) { say(why, cap, "at most %u registrations", MAX_ENTRIES); return -1; }
	for (unsigned k = 0; k < g_nEnt; k++)
		if (g_ent[k].goal == goal && !strcmp(g_ent[k].name, name)) { say(why, cap, "a %s named %s was already registered here", goal ? "goal" : "plan", name); return -1; }
	if (goal) {
		same = find_same_goal(classId, caller);
		if (same == -2) { say(why, cap, "a fault reading the registry"); return -1; }
		if (same >= 0) { say(why, cap, "the registry already holds a goal with caller id %08X and class id 0x%X (place %d): the engine would hand that one back and register nothing", caller, (unsigned)classId, same); return -1; }
	}
	__try { before = goal ? g_env.goalCount() : g_env.planCount(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { say(why, cap, "a fault reading the registry's size"); return -1; }
	if (before < 0 || before > SCAN_MAX) { say(why, cap, "the registry says it holds %d %ss", before, goal ? "goal" : "plan"); return -1; }
	len = (unsigned)strlen(name); size = goal ? g_env.lay.goalSize : g_env.lay.planSize;
	nm = (char *)heap_alloc(len + 1u); obj = heap_alloc(size);
	if (!nm || !obj) { say(why, cap, "out of memory"); return -1; }
	memcpy(nm, name, len + 1u);
	if (!build_proto(goal, obj, classId, nm, trainable, caller, vt)) { say(why, cap, "a fault building the prototype"); return -1; }
	if (!call_register(goal, obj, &idx)) { say(why, cap, "a fault inside the registry's own Register%s", goal ? "Goal" : "Plan"); return -1; }
	e = &g_ent[g_nEnt];
	e->goal = goal; e->idx = idx; e->classId = classId; e->caller = caller; e->trainable = trainable; e->name = nm; e->proto = obj; e->vt = vt; e->cls = cls;
	if (idx != before) { say(why, cap, "the registry put the new %s at place %d, not at the next place %d", goal ? "goal" : "plan", idx, before); return -1; }
	if (!entry_ok(*e, why, cap)) return -1;
	{
		int now = 0;
		__try { now = goal ? g_env.goalCount() : g_env.planCount(); } __except (EXCEPTION_EXECUTE_HANDLER) { now = -1; }
		if (now != before + 1) { say(why, cap, "the registry holds %d %ss after the add, not %d", now, goal ? "goal" : "plan", before + 1); return -1; }
	}
	g_nEnt++; if (goal) g_nGoals++; else g_nPlans++;
	if (g_env.log) {
		if (goal) g_env.log("registry: added goal %d \"%s\" (class id 0x%X, caller id %08X, %s)", idx, name, (unsigned)classId, caller, trainable ? "trainable" : "not trainable: the game's own learning skips it");
		else      g_env.log("registry: added plan %d \"%s\" (class id %d, caller id %08X)", idx, name, classId, caller);
	}
	return idx;
}

int behreg_goal(const char *name, int classId, unsigned callerId, bool trainable, char *why, unsigned cap) { return add(0, true, name, classId, callerId, trainable, why, cap); }
int behreg_plan(const char *name, int classId, unsigned callerId, char *why, unsigned cap)                  { return add(0, false, name, classId, callerId, false, why, cap); }
int behreg_goal_in(int cls, const char *name, int classId, unsigned callerId, bool trainable, char *why, unsigned cap) { return add(cls, true, name, classId, callerId, trainable, why, cap); }
int behreg_plan_in(int cls, const char *name, int classId, unsigned callerId, char *why, unsigned cap)                  { return add(cls, false, name, classId, callerId, false, why, cap); }

bool behreg_holds(char *why, unsigned cap)
{
	unsigned i;
	if (!g_inited && !(g_envSet && g_nEnt)) { say(why, cap, "the registration module is not built"); return false; }
	for (i = 0; i < g_nEnt; i++) if (!entry_ok(g_ent[i], why, cap)) return false;
	return true;
}

bool behreg_holds_class(int cls, char *why, unsigned cap)
{
	unsigned i, n = 0;
	if (!g_envSet || cls < 0 || (unsigned)cls >= g_nCls) { say(why, cap, "class %d was not built here", cls); return false; }
	for (i = 0; i < g_nEnt; i++) if (g_ent[i].cls == cls) { if (!entry_ok(g_ent[i], why, cap)) return false; n++; }
	if (!n) { say(why, cap, "nothing of class %d is registered", cls); return false; }
	return true;
}

unsigned behreg_goals(void) { return g_nGoals; }
unsigned behreg_plans(void) { return g_nPlans; }

void behreg_reset(void)
{
	memset(g_ent, 0, sizeof(g_ent)); memset(&g_env, 0, sizeof(g_env));
	g_nEnt = g_nGoals = g_nPlans = 0; g_inited = false; g_goalVt = g_planVt = NULL;
	g_envSet = false; g_nCls = 0; memset(g_clsGoalVt, 0, sizeof(g_clsGoalVt)); memset(g_clsPlanVt, 0, sizeof(g_clsPlanVt));
}
