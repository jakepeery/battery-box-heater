// Logic tests that run on a PC: pio test -e native
#include <math.h>
#include <string.h>
#include <unity.h>

#include "output_test.h"
#include "probe_filter.h"
#include "shunt_protocol.h"

void setUp() {}
void tearDown() {}

// ---- probe filter ----

static uint32_t feed(ProbeFilter& f, float c, int n, uint32_t now) {
  for (int i = 0; i < n; i++, now += 2000) f.sample(c, now);
  return now;
}

static void test_probe_needs_three_good_reads() {
  ProbeFilter f;
  TEST_ASSERT_FALSE(f.usable(0));
  f.sample(20, 0);
  f.sample(20, 2000);
  TEST_ASSERT_FALSE(f.usable(2000));
  f.sample(20, 4000);
  TEST_ASSERT_TRUE(f.usable(4000));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 20, f.value());
}

static void test_offset_corrects_the_value_but_not_the_checks() {
  ProbeFilter f;
  f.setOffset(-3);
  TEST_ASSERT_TRUE(isnan(f.value()));
  uint32_t now = feed(f, 20, 3, 0);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 17, f.value());
  // The power-on value is still recognized, and a new offset isn't a sudden jump.
  TEST_ASSERT_TRUE(f.sample(85, now) == ReadResult::PowerOnValue);
  f.setOffset(5);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 25, f.value());
  TEST_ASSERT_TRUE(f.sample(20, now + 2000) == ReadResult::Accepted);
  TEST_ASSERT_EQUAL(0, f.counts().spikes);
}

static void test_reset_counts_keeps_the_reading() {
  ProbeFilter f;
  uint32_t now = feed(f, 20, 3, 0);
  f.sample(40, now);  // held as a spike
  TEST_ASSERT_EQUAL(1, f.counts().spikes);
  f.resetCounts();
  TEST_ASSERT_EQUAL(0, f.counts().spikes);
  TEST_ASSERT_EQUAL(0, f.counts().accepted);
  TEST_ASSERT_TRUE(f.usable(now));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 20, f.value());
}

static void test_one_bad_read_changes_nothing() {
  ProbeFilter f;
  uint32_t now = feed(f, 20, 3, 0);
  f.failed(now);
  TEST_ASSERT_TRUE(f.usable(now));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 20, f.value());
  TEST_ASSERT_EQUAL(1, f.counts().rejected);
}

static void test_silent_probe_goes_stale_and_must_recover() {
  ProbeFilter f;
  f.setLimits(SPIKE_PLATE_C, STALE_PLATE_MS);
  feed(f, 20, 3, 0);  // last good read at 4000
  TEST_ASSERT_TRUE(f.usable(4000 + STALE_PLATE_MS));
  TEST_ASSERT_FALSE(f.usable(4001 + STALE_PLATE_MS));  // even before tick() runs
  f.tick(30000);
  TEST_ASSERT_EQUAL(1, f.counts().staleEvents);
  f.sample(21, 30000);
  f.sample(21, 32000);
  TEST_ASSERT_FALSE(f.usable(32000));
  f.sample(21, 34000);
  TEST_ASSERT_TRUE(f.usable(34000));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 21, f.value());
}

static void test_recovery_reads_must_be_in_a_row() {
  ProbeFilter f;
  f.sample(20, 0);
  f.sample(20, 2000);
  f.failed(4000);
  f.sample(20, 6000);
  TEST_ASSERT_FALSE(f.usable(6000));
}

static void test_single_spike_is_ignored() {
  ProbeFilter f;
  uint32_t now = feed(f, 20, 3, 0);
  TEST_ASSERT_TRUE(f.sample(40, now) == ReadResult::HeldAsSpike);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 20, f.value());
  TEST_ASSERT_TRUE(f.sample(20, now + 2000) == ReadResult::Accepted);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 20, f.value());
}

static void test_real_jump_is_accepted_on_second_read() {
  ProbeFilter f;
  uint32_t now = feed(f, 20, 3, 0);
  f.sample(40, now);
  TEST_ASSERT_TRUE(f.sample(41, now + 2000) == ReadResult::Accepted);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 41, f.value());
}

static void test_bad_values_are_rejected() {
  ProbeFilter f;
  TEST_ASSERT_TRUE(f.sample(NAN, 0) == ReadResult::OutOfRange);
  TEST_ASSERT_TRUE(f.sample(-127, 0) == ReadResult::OutOfRange);
  TEST_ASSERT_TRUE(f.sample(126, 0) == ReadResult::OutOfRange);
  TEST_ASSERT_TRUE(f.sample(85, 0) == ReadResult::PowerOnValue);
  TEST_ASSERT_FALSE(f.everRead());
}

static void test_85_is_believed_when_already_that_hot() {
  ProbeFilter f;
  uint32_t now = feed(f, 83, 3, 0);
  TEST_ASSERT_TRUE(f.sample(85, now) == ReadResult::Accepted);
}

static void test_probe_survives_clock_rollover() {
  ProbeFilter f;
  const uint32_t start = 0xFFFFFFFFu - 3000;
  f.sample(20, start);
  f.sample(20, start + 2000);
  f.sample(20, start + 4000);  // wrapped past zero
  TEST_ASSERT_TRUE(f.usable(start + 5000));
  TEST_ASSERT_FALSE(f.usable(start + 4001 + STALE_SLOW_MS));
}

// ---- output tests ----

struct Bench {
  ZoneTemps z[ZONE_COUNT];
  OutputTest t;
  Bench() {
    for (auto& zone : z) {
      zone.plateUsable = true;
      zone.plateC = 10;
      zone.batteryUsable[0] = zone.batteryUsable[1] = true;
      zone.batteryC[0] = zone.batteryC[1] = 5;
    }
  }
};

static void test_outputs_start_off() {
  OutputTest t;
  for (uint8_t i = 0; i < OUT_COUNT; i++) TEST_ASSERT_FALSE(t.on(i));
}

static void test_zone_refused_without_plate_probe() {
  Bench b;
  b.z[0].plateUsable = false;
  TEST_ASSERT_NOT_NULL(b.t.start(OUT_ZONE1, 60, PLATE_MAX_C, b.z, 0));
  TEST_ASSERT_FALSE(b.t.on(OUT_ZONE1));
}

static void test_zone_stops_when_plate_probe_is_lost() {
  Bench b;
  TEST_ASSERT_NULL(b.t.start(OUT_ZONE1, 60, PLATE_MAX_C, b.z, 0));
  b.z[0].plateUsable = false;
  b.t.tick(b.z, 1000);
  TEST_ASSERT_FALSE(b.t.on(OUT_ZONE1));
  TEST_ASSERT_NOT_NULL(b.t.takeStopReason(OUT_ZONE1));
  TEST_ASSERT_NULL(b.t.takeStopReason(OUT_ZONE1));
}

static void test_zone_stops_at_plate_limit() {
  Bench b;
  b.t.start(OUT_ZONE2, 600, PLATE_MAX_C, b.z, 0);
  b.z[1].plateC = PLATE_MAX_C - 0.1f;
  b.t.tick(b.z, 1000);
  TEST_ASSERT_TRUE(b.t.on(OUT_ZONE2));
  b.z[1].plateC = PLATE_MAX_C;
  b.t.tick(b.z, 2000);
  TEST_ASSERT_FALSE(b.t.on(OUT_ZONE2));
}

static void test_plate_limit_can_be_lowered_not_raised() {
  Bench b;
  b.t.start(OUT_ZONE1, 600, 30, b.z, 0);
  b.z[0].plateC = 30;
  b.t.tick(b.z, 1000);
  TEST_ASSERT_FALSE(b.t.on(OUT_ZONE1));

  const float tooHigh[] = {200.0f, NAN};
  for (float limit : tooHigh) {
    Bench c;
    TEST_ASSERT_NULL(c.t.start(OUT_ZONE1, 600, limit, c.z, 0));
    c.z[0].plateC = PLATE_MAX_C;
    c.t.tick(c.z, 1000);
    TEST_ASSERT_FALSE(c.t.on(OUT_ZONE1));
  }
}

static void test_zone_stops_on_hot_battery_or_nan() {
  Bench b;
  b.t.start(OUT_ZONE1, 600, PLATE_MAX_C, b.z, 0);
  b.z[0].batteryC[1] = BATT_HIGH_C;
  b.t.tick(b.z, 1000);
  TEST_ASSERT_FALSE(b.t.on(OUT_ZONE1));

  Bench c;
  c.t.start(OUT_ZONE1, 600, PLATE_MAX_C, c.z, 0);
  c.z[0].plateC = NAN;
  c.t.tick(c.z, 1000);
  TEST_ASSERT_FALSE(c.t.on(OUT_ZONE1));
}

static void test_zone_stops_if_plate_never_warms() {
  Bench b;
  b.t.start(OUT_ZONE1, 7200, PLATE_MAX_C, b.z, 0);
  b.t.tick(b.z, RISE_WINDOW_MS - 1);
  TEST_ASSERT_TRUE(b.t.on(OUT_ZONE1));
  b.t.tick(b.z, RISE_WINDOW_MS);
  TEST_ASSERT_FALSE(b.t.on(OUT_ZONE1));

  Bench c;
  c.t.start(OUT_ZONE1, 7200, PLATE_MAX_C, c.z, 0);
  c.z[0].plateC += RISE_MIN_C + 0.1f;
  c.t.tick(c.z, 60000);
  c.t.tick(c.z, RISE_WINDOW_MS + 1);
  TEST_ASSERT_TRUE(c.t.on(OUT_ZONE1));
}

static void test_only_one_zone_at_a_time() {
  Bench b;
  TEST_ASSERT_NULL(b.t.start(OUT_ZONE1, 60, PLATE_MAX_C, b.z, 0));
  TEST_ASSERT_NOT_NULL(b.t.start(OUT_ZONE2, 60, PLATE_MAX_C, b.z, 0));
  TEST_ASSERT_NULL(b.t.start(OUT_FAN1, 60, PLATE_MAX_C, b.z, 0));
}

static void test_every_test_is_timed() {
  Bench b;
  TEST_ASSERT_NOT_NULL(b.t.start(OUT_FAN1, 0, PLATE_MAX_C, b.z, 0));
  TEST_ASSERT_NOT_NULL(b.t.start(OUT_FAN1, TEST_MAX_S + 1, PLATE_MAX_C, b.z, 0));
  TEST_ASSERT_NOT_NULL(b.t.start(OUT_COUNT, 60, PLATE_MAX_C, b.z, 0));
  const uint32_t start = 0xFFFFFFFFu - 10000;  // runs across the clock rollover
  TEST_ASSERT_NULL(b.t.start(OUT_FAN1, 60, PLATE_MAX_C, b.z, start));
  b.t.tick(b.z, start + 59999);
  TEST_ASSERT_TRUE(b.t.on(OUT_FAN1));
  b.t.tick(b.z, start + 60000);
  TEST_ASSERT_FALSE(b.t.on(OUT_FAN1));
}

static void test_stop_all() {
  Bench b;
  b.t.start(OUT_ZONE1, 60, PLATE_MAX_C, b.z, 0);
  b.t.start(OUT_FAN1, 60, PLATE_MAX_C, b.z, 0);
  b.t.stopAll("button");
  for (uint8_t i = 0; i < OUT_COUNT; i++) TEST_ASSERT_FALSE(b.t.on(i));
}

// ---- shunt protocol ----

// The example from the KG-F manual.
static const char* LIVE = ":r50=2,215,2056,200,5408,4592,9437,14353,134,0,0,0,162,30682,\r\n";

static void test_shunt_request() {
  char buf[32];
  TEST_ASSERT_EQUAL(13, buildShuntRequest(buf, sizeof buf, 2, ShuntRead::Live));
  TEST_ASSERT_EQUAL_STRING(":R50=2,2,1,\r\n", buf);
  TEST_ASSERT_EQUAL(0, buildShuntRequest(buf, 5, 2, ShuntRead::Live));
}

static void test_shunt_live_reply() {
  ShuntReply r;
  ShuntLive v;
  TEST_ASSERT_TRUE(parseShuntReply(LIVE, r));
  TEST_ASSERT_TRUE(r.checksumOk);
  TEST_ASSERT_EQUAL(2, r.address);
  TEST_ASSERT_TRUE(decodeShuntLive(r, v));
  TEST_ASSERT_FLOAT_WITHIN(0.001, 20.56, v.volts);
  TEST_ASSERT_FLOAT_WITHIN(0.001, 2.0, v.amps);
  TEST_ASSERT_FLOAT_WITHIN(0.001, 5.408, v.remainingAh);
  TEST_ASSERT_FLOAT_WITHIN(0.001, 34, v.tempC);
}

static void test_shunt_corrupt_replies_are_refused() {
  ShuntReply r;
  ShuntLive v;
  TEST_ASSERT_TRUE(parseShuntReply(":r50=2,215,2057,200,5408,4592,9437,14353,134,0,0,0,162,30682,", r));
  TEST_ASSERT_FALSE(r.checksumOk);
  TEST_ASSERT_FALSE(decodeShuntLive(r, v));

  const char* junk[] = {"", "hello", ":r", ":r50", ":r50=", ":r50=2,215,", ":r50=2,215,20x6,", ":r50=2,215,99999999999999999999,",
                        ":r50=2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,"};
  for (const char* j : junk) TEST_ASSERT_FALSE_MESSAGE(parseShuntReply(j, r), j);
}

static void test_shunt_capacity() {
  // 17 settings; index 8 is capacity in tenths of an Ah. 8000 = 800 Ah.
  int64_t v[17] = {3000, 100, 2000, 2000, 10000, 151, 10, 7, 8000, 120, 90, 101, 0, 0, 2, 12, 13};
  ShuntReply r;
  r.function = 51;
  r.count = 17;
  r.checksumOk = true;
  memcpy(r.values, v, sizeof v);
  float ah = 0;
  TEST_ASSERT_TRUE(decodeShuntCapacity(r, ah));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 800, ah);
  r.checksumOk = false;
  TEST_ASSERT_FALSE(decodeShuntCapacity(r, ah));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_probe_needs_three_good_reads);
  RUN_TEST(test_reset_counts_keeps_the_reading);
  RUN_TEST(test_offset_corrects_the_value_but_not_the_checks);
  RUN_TEST(test_one_bad_read_changes_nothing);
  RUN_TEST(test_silent_probe_goes_stale_and_must_recover);
  RUN_TEST(test_recovery_reads_must_be_in_a_row);
  RUN_TEST(test_single_spike_is_ignored);
  RUN_TEST(test_real_jump_is_accepted_on_second_read);
  RUN_TEST(test_bad_values_are_rejected);
  RUN_TEST(test_85_is_believed_when_already_that_hot);
  RUN_TEST(test_probe_survives_clock_rollover);
  RUN_TEST(test_outputs_start_off);
  RUN_TEST(test_zone_refused_without_plate_probe);
  RUN_TEST(test_zone_stops_when_plate_probe_is_lost);
  RUN_TEST(test_zone_stops_at_plate_limit);
  RUN_TEST(test_plate_limit_can_be_lowered_not_raised);
  RUN_TEST(test_zone_stops_on_hot_battery_or_nan);
  RUN_TEST(test_zone_stops_if_plate_never_warms);
  RUN_TEST(test_only_one_zone_at_a_time);
  RUN_TEST(test_every_test_is_timed);
  RUN_TEST(test_stop_all);
  RUN_TEST(test_shunt_request);
  RUN_TEST(test_shunt_live_reply);
  RUN_TEST(test_shunt_corrupt_replies_are_refused);
  RUN_TEST(test_shunt_capacity);
  return UNITY_END();
}
