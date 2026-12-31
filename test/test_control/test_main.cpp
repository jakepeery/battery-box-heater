// Tests for automatic control, alerts, settings, and WiFi decisions: pio test -e native
#include <math.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>

#include "alerts.h"
#include "drain_limit.h"
#include "fan_control.h"
#include "heater_control.h"
#include "night.h"
#include "settings.h"
#include "wifi_policy.h"

void setUp() {}
void tearDown() {}

constexpr uint32_t MINUTE = 60000;
constexpr uint32_t HOUR = 60 * MINUTE;

// A bench with every probe working, that the control can be run against.
struct Bench {
  Settings set;
  HeaterInputs in;
  HeaterControl heat;
  uint32_t now = 1000;

  explicit Bench(float batteryF = 60, float plateF = 60) {
    in.heatMode = true;
    for (uint8_t z = 0; z < ZONE_COUNT; z++) {
      in.zoneAuto[z] = true;
      plate(z, plateF);
      battery(z, batteryF, batteryF);
    }
    in.airUsable[0] = in.airUsable[1] = true;
    in.airC[0] = in.airC[1] = fToC(50);
  }
  void plate(uint8_t z, float f) {
    in.zones[z].plateUsable = true;
    in.zones[z].plateC = fToC(f);
  }
  void battery(uint8_t z, float f0, float f1) {
    in.zones[z].batteryUsable[0] = in.zones[z].batteryUsable[1] = true;
    in.zones[z].batteryC[0] = fToC(f0);
    in.zones[z].batteryC[1] = fToC(f1);
  }
  void tick() {
    heat.tick(in, set, now);
    for (uint8_t z = 0; z < ZONE_COUNT; z++) in.padsOn[z] = heat.zone(z).on;
    now += 1000;
  }
  // Plates warm when their pads are on, so the warming check passes.
  void run(uint32_t ms, bool platesRespond = true) {
    for (uint32_t t = 0; t < ms; t += 1000) {
      if (platesRespond) {
        for (uint8_t z = 0; z < ZONE_COUNT; z++) {
          if (in.padsOn[z]) in.zones[z].plateC += 0.01f;
          else if (in.zones[z].plateC > fToC(50)) in.zones[z].plateC -= 0.002f;
        }
      }
      tick();
    }
  }
  bool on(uint8_t z) { return heat.zone(z).on; }
  ZoneState state(uint8_t z) { return heat.zone(z).state; }
};

// ---- heating ----

static void test_warm_batteries_need_no_heat() {
  Bench b(60);
  b.run(MINUTE);
  for (uint8_t z = 0; z < ZONE_COUNT; z++) TEST_ASSERT_FALSE(b.on(z));
}

static void test_colder_battery_starts_its_own_zone_only() {
  Bench b(60);
  b.battery(1, 45, 39);
  b.tick();
  TEST_ASSERT_TRUE(b.on(1));
  TEST_ASSERT_FALSE(b.on(0));
  TEST_ASSERT_FLOAT_WITHIN(0.1, 75, b.heat.zone(1).targetF);
}

static void test_heats_until_heat_off() {
  Bench b(39);
  b.tick();
  b.battery(0, 45, 49);
  b.tick();
  TEST_ASSERT_TRUE(b.on(0));
  b.battery(0, 50, 51);
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  b.battery(0, 45, 45);  // doesn't restart until it's below heatOn
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
}

static void test_plate_is_held_at_target() {
  Bench b(39);
  b.tick();
  b.plate(0, 76);
  b.tick();
  TEST_ASSERT_TRUE(b.on(0));  // inside the band: unchanged
  b.plate(0, 77.1);
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  b.plate(0, 76);
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  b.plate(0, 74.9);
  b.tick();
  TEST_ASSERT_TRUE(b.on(0));
}

static void test_target_steps_up_to_the_cap() {
  Bench b(30);
  b.tick();
  b.run(16 * MINUTE);
  TEST_ASSERT_FLOAT_WITHIN(0.1, 80, b.heat.zone(0).targetF);
  b.run(5 * HOUR);
  TEST_ASSERT_FLOAT_WITHIN(0.1, 105, b.heat.zone(0).targetF);
  TEST_ASSERT_LESS_THAN_FLOAT(108.5, cToF(b.in.zones[0].plateC));
}

static void test_long_run_rests_then_tries_again() {
  Bench b(30);
  b.run(12 * HOUR + MINUTE);
  TEST_ASSERT_TRUE(b.state(0) == ZoneState::Resting);
  TEST_ASSERT_FALSE(b.on(0));
  b.run(30 * MINUTE);
  TEST_ASSERT_TRUE(b.state(0) == ZoneState::Heating);
}

static void test_modes_and_limits_stop_heat() {
  Bench b(30);
  b.tick();
  TEST_ASSERT_TRUE(b.on(0));
  b.in.zoneAuto[0] = false;
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  TEST_ASSERT_TRUE(b.on(1));
  b.in.stopAll = "low battery";
  b.tick();
  TEST_ASSERT_FALSE(b.on(1));
  b.in.stopAll = nullptr;
  b.in.heatMode = false;
  b.tick();
  for (uint8_t z = 0; z < ZONE_COUNT; z++) TEST_ASSERT_FALSE(b.on(z));
}

static void test_warm_battery_stops_zone() {
  Bench b(30);
  b.set.put(PROBE_DIFF, 30);
  b.tick();
  b.battery(0, 30, 70);
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
}

static void test_hot_plate_stops_zone_until_it_cools() {
  Bench b(30);
  b.tick();
  b.plate(0, 115);
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  TEST_ASSERT_TRUE(b.heat.zone(0).plateHigh);
  b.plate(0, 110);
  b.tick();
  TEST_ASSERT_TRUE(b.heat.zone(0).plateHigh);
  TEST_ASSERT_FALSE(b.on(0));
  b.plate(0, 70);
  b.tick();
  b.tick();
  TEST_ASSERT_TRUE(b.on(0));
}

// ---- probe failures ----

static void test_one_battery_probe_lost_uses_the_other() {
  Bench b(39);
  b.in.zones[0].batteryUsable[0] = false;
  b.tick();
  TEST_ASSERT_TRUE(b.state(0) == ZoneState::Heating);
  TEST_ASSERT_TRUE(b.on(0));
}

static void test_both_battery_probes_lost_follows_neighbor() {
  Bench b(39);
  b.in.zones[0].batteryUsable[0] = b.in.zones[0].batteryUsable[1] = false;
  b.tick();
  TEST_ASSERT_TRUE(b.heat.zone(0).following);
  TEST_ASSERT_TRUE(b.on(0));
  b.plate(0, 78);  // its own plate probe still limits it
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  TEST_ASSERT_TRUE(b.on(1));
}

static void test_plate_probe_lost_copies_neighbor_pads() {
  Bench b(39);
  b.in.zones[0].plateUsable = false;
  b.tick();
  TEST_ASSERT_TRUE(b.on(0));
  b.plate(1, 78);
  b.tick();
  TEST_ASSERT_FALSE(b.on(1));
  TEST_ASSERT_FALSE(b.on(0));
}

static void test_no_heat_without_a_battery_probe_or_plate_probe() {
  Bench b(39);
  b.in.zones[0] = ZoneTemps();
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  TEST_ASSERT_TRUE(b.state(0) == ZoneState::Stopped);
  TEST_ASSERT_TRUE(b.on(1));
}

static void test_copying_stops_when_own_battery_is_warm() {
  Bench b(39);
  b.in.zones[0].plateUsable = false;
  b.battery(0, 71, 71);
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
}

static void test_never_follows_a_neighbor_that_is_not_normal() {
  Bench b(39);
  b.in.zones[0].plateUsable = b.in.zones[1].plateUsable = false;
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  TEST_ASSERT_FALSE(b.on(1));
  TEST_ASSERT_TRUE(b.on(2));  // the other box is unaffected
  b.plate(1, 60);
  b.in.zoneAuto[1] = false;
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
}

static void test_everything_lost_means_everything_off() {
  Bench b(30);
  b.tick();
  for (uint8_t z = 0; z < ZONE_COUNT; z++) b.in.zones[z] = ZoneTemps();
  b.tick();
  for (uint8_t z = 0; z < ZONE_COUNT; z++) TEST_ASSERT_FALSE(b.on(z));
}

static void test_loose_battery_probe_is_found_and_named() {
  Bench b(60);
  b.battery(0, 62, 51);  // air is 50, so the second one looks loose
  b.run(29 * MINUTE);
  TEST_ASSERT_FALSE(b.heat.zone(0).looseProbe);
  b.run(2 * MINUTE);
  TEST_ASSERT_TRUE(b.heat.zone(0).looseProbe);
  TEST_ASSERT_EQUAL(1, b.heat.zone(0).looseBattery);
  b.battery(0, 60, 60);
  b.tick();
  TEST_ASSERT_TRUE(b.heat.zone(0).looseProbe);  // stays until cleared
  TEST_ASSERT_TRUE(b.heat.zone(0).following);
  b.heat.setLoose(0, false);
  b.tick();
  TEST_ASSERT_FALSE(b.heat.zone(0).following);
}

static void test_plate_that_never_warms_is_found() {
  Bench b(60);
  b.battery(0, 39, 39);
  b.run(14 * MINUTE, false);
  TEST_ASSERT_TRUE(b.on(0));
  b.run(2 * MINUTE, false);
  TEST_ASSERT_TRUE(b.heat.zone(0).notHeating);
  TEST_ASSERT_FALSE(b.on(0));  // its neighbor isn't heating
}

static void test_warm_plate_at_start_is_not_a_fault() {
  Bench b(39, 78);
  b.run(16 * MINUTE, false);
  TEST_ASSERT_FALSE(b.heat.zone(0).notHeating);
}

// One plate with rough physics: 64 W pads, a 1/4" aluminum plate, two 100 Ah batteries, and a
// probe that takes about a minute to respond. The probe can be knocked off into the box air, where it
// responds more slowly.
struct PlateModel {
  float plateC, batteryC, airC, probeC;
  float watts = 64;
  float contact = 3;  // W per C into the batteries. A guess until it's measured.
  bool loose = false;
  float hottestC;

  PlateModel(float batteryF, float airF)
      : plateC(fToC(batteryF)), batteryC(plateC), airC(fToC(airF)), probeC(plateC), hottestC(plateC) {}
  void second(bool on) {
    const float toBattery = contact * (plateC - batteryC);
    plateC += ((on && plateC < 50 ? watts : 0) - toBattery - 0.4f * (plateC - airC)) / 1430;
    batteryC += (toBattery - 0.4f * (batteryC - airC)) / 22000;
    probeC += loose ? (airC - probeC) / 240 : (plateC - probeC) / 60;
    if (plateC > hottestC) hottestC = plateC;
  }
};

// Runs zone 0 on the model while the rest of the bench stays warm.
static void runModel(Bench& b, PlateModel& m, uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 1000) {
    m.second(b.on(0));
    b.plate(0, cToF(roundf(m.probeC * 16) / 16));  // the probe's own step size
    b.battery(0, cToF(m.batteryC), cToF(m.batteryC));
    b.tick();
  }
}

static void test_loose_plate_probe_during_a_run_is_found() {
  for (float airF : {0.0f, 20.0f, 40.0f}) {
    Bench b(60);
    PlateModel m(33, airF);
    runModel(b, m, HOUR);
    TEST_ASSERT_TRUE(b.state(0) == ZoneState::Heating);
    TEST_ASSERT_FALSE(b.heat.zone(0).notHeating);
    m.loose = true;
    runModel(b, m, 15 * MINUTE);
    TEST_ASSERT_TRUE(b.heat.zone(0).notHeating);
    TEST_ASSERT_FALSE(b.on(0));  // its neighbor isn't heating
  }
}

static void test_pads_that_lose_power_during_a_run_are_found() {
  Bench b(60);
  PlateModel m(33, 10);
  runModel(b, m, HOUR);
  m.watts = 0;
  runModel(b, m, 15 * MINUTE);
  TEST_ASSERT_TRUE(b.heat.zone(0).notHeating);
}

static void test_healthy_runs_are_never_called_runaway() {
  for (float batteryF : {-10.0f, 10.0f, 38.0f}) {
    for (float contact : {1.0f, 3.0f, 10.0f}) {
      for (float watts : {32.0f, 50.0f, 70.0f}) {  // one pad out, low voltage, and charging
        Bench b(60);
        PlateModel m(batteryF, batteryF);
        m.watts = watts;
        m.contact = contact;
        runModel(b, m, 3 * HOUR);
        m.airC -= 40;  // far worse than opening the bench on a cold night
        runModel(b, m, 5 * HOUR);
        TEST_ASSERT_FALSE(b.heat.zone(0).notHeating);
      }
    }
  }
}

static void test_stuck_heater_is_found() {
  Bench b(60, 60);
  b.run(11 * MINUTE, false);
  for (int i = 0; i < 10; i++) {
    b.plate(2, 60 + i);
    b.run(MINUTE, false);
  }
  TEST_ASSERT_TRUE(b.heat.zone(2).stuckOn);
  TEST_ASSERT_FALSE(b.heat.zone(0).stuckOn);
}

static void test_slow_warming_while_off_is_not_stuck() {
  Bench b(60, 60);
  for (int i = 0; i < 24; i++) {  // a mild day: 2 F an hour
    b.plate(0, 60 + i * 0.5f);
    b.run(15 * MINUTE, false);
  }
  TEST_ASSERT_FALSE(b.heat.zone(0).stuckOn);
}

static void test_staying_cold_warning() {
  Bench b(30);
  b.run(59 * MINUTE);
  TEST_ASSERT_FALSE(b.heat.zone(0).stayingCold);
  b.run(2 * MINUTE);
  TEST_ASSERT_TRUE(b.heat.zone(0).stayingCold);
}

static void test_heating_survives_clock_rollover() {
  Bench b(30);
  b.now = 0xFFFFFFFFu - 20 * MINUTE;
  b.run(HOUR);
  TEST_ASSERT_TRUE(b.state(0) == ZoneState::Heating);
  TEST_ASSERT_GREATER_THAN_FLOAT(79, b.heat.zone(0).targetF);
}

// ---- night heating ----

static Night nightWith(uint16_t minutesLeft) {
  Night n;
  n.active = true;
  n.minutesLeft = minutesLeft;
  return n;
}

static void test_night_hours() {
  Settings s;
  TEST_ASSERT_FALSE(nightAt(0, s).active);  // off unless chosen
  s.put(NIGHT_HEAT, 1);                     // 5 PM to 8 AM
  TEST_ASSERT_FALSE(nightAt(-1, s).active);  // no clock
  TEST_ASSERT_FALSE(nightAt(16 * 60 + 59, s).active);
  TEST_ASSERT_TRUE(nightAt(17 * 60, s).active);
  TEST_ASSERT_EQUAL(15 * 60, nightAt(17 * 60, s).minutesLeft);
  TEST_ASSERT_EQUAL(8 * 60, nightAt(0, s).minutesLeft);
  TEST_ASSERT_EQUAL(1, nightAt(8 * 60 - 1, s).minutesLeft);
  TEST_ASSERT_FALSE(nightAt(8 * 60, s).active);
  s.put(NIGHT_START, 1);  // doesn't cross midnight
  TEST_ASSERT_FALSE(nightAt(0, s).active);
  TEST_ASSERT_TRUE(nightAt(2 * 60, s).active);
  s.put(READY_BY, 1);  // no length
  TEST_ASSERT_FALSE(nightAt(60, s).active);
}

static void test_night_lets_batteries_cool_to_the_limit() {
  Bench b(30);
  b.in.night = nightWith(10 * 60);  // 10 F to go at 4 F an hour is 2.5 hours, so there's time
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  TEST_ASSERT_TRUE(b.heat.zone(0).waiting);
  b.battery(0, 19, 30);
  b.tick();
  TEST_ASSERT_TRUE(b.on(0));
  TEST_ASSERT_FALSE(b.on(1));
  b.battery(0, 24.5, 30);
  b.tick();
  TEST_ASSERT_TRUE(b.state(0) == ZoneState::Heating);
  b.battery(0, 25.1, 30);
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
}

static void test_nightfall_ends_a_day_run() {
  Bench b(39);
  b.tick();
  TEST_ASSERT_TRUE(b.on(0));
  b.in.night = nightWith(15 * 60);
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
}

static void test_morning_warm_up_starts_in_time_and_keeps_going() {
  Bench b(30);
  b.battery(1, 20, 22);  // needs 5 hours
  b.in.night = nightWith(301);
  b.tick();
  TEST_ASSERT_FALSE(b.on(1));
  b.in.night = nightWith(300);
  b.tick();
  TEST_ASSERT_TRUE(b.on(1));
  TEST_ASSERT_TRUE(b.heat.zone(1).warmingUp);
  TEST_ASSERT_FALSE(b.on(0));  // this one needs only 2.5 hours
  // Warms faster than expected, and still doesn't stop early.
  b.battery(1, 38, 39);
  b.in.night = nightWith(200);
  b.tick();
  TEST_ASSERT_TRUE(b.state(1) == ZoneState::Heating);
  // Morning: the ordinary rules, without starting the run again.
  b.in.night = Night();
  b.tick();
  TEST_ASSERT_TRUE(b.state(1) == ZoneState::Heating);
  TEST_ASSERT_FALSE(b.heat.zone(1).warmingUp);
  TEST_ASSERT_TRUE(b.on(0));
  b.battery(1, 50, 51);
  b.tick();
  TEST_ASSERT_FALSE(b.on(1));
}

static void test_night_keeps_the_safety_rules() {
  Bench b(15);
  b.in.night = nightWith(600);
  b.in.stopAll = "Stopped: battery charge is low";
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  b.in.stopAll = nullptr;
  b.plate(0, 120);
  b.tick();
  TEST_ASSERT_FALSE(b.on(0));
  TEST_ASSERT_TRUE(b.on(1));
  for (uint8_t z = 0; z < ZONE_COUNT; z++) b.in.zones[z] = ZoneTemps();
  b.tick();
  for (uint8_t z = 0; z < ZONE_COUNT; z++) TEST_ASSERT_FALSE(b.on(z));
}

static void test_night_cold_warning_uses_the_night_limit() {
  Bench b(19);
  b.in.night = nightWith(900);
  b.run(2 * HOUR);
  TEST_ASSERT_FALSE(b.heat.zone(0).stayingCold);  // 19 F is where night heating works
  for (uint8_t z = 0; z < ZONE_COUNT; z++) b.battery(z, 12, 12);
  b.run(61 * MINUTE);
  TEST_ASSERT_TRUE(b.heat.zone(0).stayingCold);
}

// ---- fans ----

static FanInputs air(float f) {
  FanInputs in;
  in.allowed = true;
  in.airUsable[0] = in.airUsable[1] = true;
  in.airF[0] = f;
  in.airF[1] = 60;
  return in;
}

static void test_fans_stage_by_air() {
  Settings s;
  FanControl f;
  f.tick(air(87), s, 0);
  TEST_ASSERT_FALSE(f.on(0));
  f.tick(air(89), s, 1000);
  TEST_ASSERT_TRUE(f.on(0));
  TEST_ASSERT_FALSE(f.on(1));
  f.tick(air(96), s, 2000);
  TEST_ASSERT_TRUE(f.on(1));
  f.tick(air(85), s, 5 * MINUTE);
  TEST_ASSERT_TRUE(f.on(0));  // still above fanOff
  f.tick(air(83), s, 6 * MINUTE);
  TEST_ASSERT_FALSE(f.on(0));
  TEST_ASSERT_FALSE(f.on(1));
}

static void test_fan_minimum_run() {
  Settings s;
  FanControl f;
  f.tick(air(89), s, 0);
  f.tick(air(80), s, MINUTE);
  TEST_ASSERT_TRUE(f.on(0));
  f.tick(air(80), s, 2 * MINUTE);
  TEST_ASSERT_FALSE(f.on(0));
}

static void test_fans_without_air_probes() {
  Settings s;
  FanControl f;
  FanInputs in;
  in.allowed = true;
  in.batteryUsable[3] = true;
  in.batteryF[3] = 60;
  f.tick(in, s, 0);
  TEST_ASSERT_FALSE(f.on(0));
  in.batteryF[3] = 82;
  f.tick(in, s, 1000);
  TEST_ASSERT_TRUE(f.on(0));
  TEST_ASSERT_TRUE(f.on(1));
  in.batteryUsable[3] = false;  // nothing left to go by: hold
  f.tick(in, s, HOUR);
  TEST_ASSERT_TRUE(f.on(0));
}

static void test_hot_battery_runs_fans() {
  Settings s;
  FanControl f;
  FanInputs in = air(70);
  in.batteryUsable[0] = true;
  in.batteryF[0] = 101;
  f.tick(in, s, 0);
  TEST_ASSERT_TRUE(f.on(0));
  TEST_ASSERT_TRUE(f.on(1));
  in.allowed = false;
  f.tick(in, s, 1000);
  TEST_ASSERT_FALSE(f.on(0));
}

static void test_cooling_weak_alarm() {
  Settings s;
  FanControl f;
  f.tick(air(112), s, 0);
  f.tick(air(112), s, 9 * MINUTE);
  TEST_ASSERT_FALSE(f.coolingWeak());
  f.tick(air(112), s, 10 * MINUTE);
  TEST_ASSERT_TRUE(f.coolingWeak());
  f.tick(air(105), s, 11 * MINUTE);
  TEST_ASSERT_FALSE(f.coolingWeak());
}

// ---- drain limit ----

static void test_amp_hour_limit() {
  Settings s;
  DrainLimit d;
  BatteryLevel none;
  d.tick(149, none, s);
  TEST_ASSERT_NULL(d.stopReason());
  d.tick(150, none, s);
  TEST_ASSERT_NOT_NULL(d.stopReason());
  d.tick(140, none, s);
  TEST_ASSERT_NOT_NULL(d.stopReason());
  s.put(AH_LIMIT, 200);  // raising it resumes right away
  d.tick(140, none, s);
  TEST_ASSERT_NULL(d.stopReason());
  s.put(AH_LIMIT, 0);
  d.tick(900, none, s);
  TEST_ASSERT_NULL(d.stopReason());
}

static void test_voltage_and_charge_limits() {
  Settings s;
  DrainLimit d;
  BatteryLevel v;
  v.voltsKnown = v.socKnown = true;
  v.volts = 12.3;
  v.soc = 80;
  d.tick(0, v, s);
  TEST_ASSERT_TRUE(d.active(DrainLimit::LowVolts));
  v.volts = 12.8;
  d.tick(0, v, s);
  TEST_ASSERT_TRUE(d.active(DrainLimit::LowVolts));
  v.volts = 13.1;
  d.tick(0, v, s);
  TEST_ASSERT_NULL(d.stopReason());
  v.soc = 29;
  d.tick(0, v, s);
  TEST_ASSERT_TRUE(d.active(DrainLimit::LowCharge));
  v.soc = 34;
  d.tick(0, v, s);
  TEST_ASSERT_TRUE(d.active(DrainLimit::LowCharge));
  d.tick(0, BatteryLevel(), s);  // no battery reading: carry on heating
  TEST_ASSERT_NULL(d.stopReason());
}

static void test_rolling_total_forgets_after_a_day() {
  RollingAh r;
  for (int h = 0; h < 10; h++) r.add(5, HOUR);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 50, r.total());
  RollingAh copy;
  copy.restore(r.saved());
  TEST_ASSERT_FLOAT_WITHIN(0.01, 50, copy.total());
  for (int h = 0; h < 24; h++) copy.add(0, HOUR);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 0, copy.total());
  RollingAh::Saved bad;
  bad.hours[0] = NAN;
  copy.restore(bad);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 0, copy.total());
}

// ---- alerts ----

static void test_alert_is_listed_until_cleared() {
  AlertList a;
  TEST_ASSERT_TRUE(a.set(AlertKind::PlateHot, 2, true, 5) == AlertList::Change::Raised);
  TEST_ASSERT_TRUE(a.set(AlertKind::PlateHot, 2, true, 6) == AlertList::Change::None);
  TEST_ASSERT_TRUE(a.urgentSounding());
  a.set(AlertKind::PlateHot, 2, false, 7);
  TEST_ASSERT_FALSE(a.urgentSounding());
  TEST_ASSERT_EQUAL(1, a.count());
  TEST_ASSERT_TRUE(a.clear(AlertKind::PlateHot, 2));
  TEST_ASSERT_EQUAL(0, a.count());
}

static void test_silence_is_per_alert() {
  AlertList a;
  a.set(AlertKind::PlateHot, 0, true, 0);
  a.silence(AlertKind::PlateHot, 0);
  TEST_ASSERT_FALSE(a.urgentSounding());
  a.set(AlertKind::PlateHot, 1, true, 0);
  TEST_ASSERT_TRUE(a.urgentSounding());
  TEST_ASSERT_EQUAL(1, a.silenceActive());
  TEST_ASSERT_FALSE(a.urgentSounding());
}

static void test_cleared_alert_comes_back_and_sounds() {
  AlertList a;
  a.set(AlertKind::DrainLimit, 0, true, 0);
  a.silence(AlertKind::DrainLimit, 0);
  a.clear(AlertKind::DrainLimit, 0);
  TEST_ASSERT_TRUE(a.set(AlertKind::DrainLimit, 0, true, 0) == AlertList::Change::Raised);
  TEST_ASSERT_TRUE(a.warningSounding());
}

static void test_full_list_still_takes_urgent_alerts() {
  AlertList a;
  for (uint8_t i = 0; i < AlertList::MAX; i++) a.set(AlertKind::ProbeFault, i, true, 0);
  TEST_ASSERT_TRUE(a.set(AlertKind::BatteryHot, 0, true, 0) == AlertList::Change::Raised);
  TEST_ASSERT_TRUE(a.urgentSounding());
}

static void test_alert_ids() {
  char id[32];
  AlertKind k;
  uint8_t i;
  alertId(AlertKind::StuckOn, 3, id, sizeof id);
  TEST_ASSERT_EQUAL_STRING("heater-stuck-on-4", id);
  TEST_ASSERT_TRUE(alertFromId(id, k, i));
  TEST_ASSERT_TRUE(k == AlertKind::StuckOn);
  TEST_ASSERT_EQUAL(3, i);
  TEST_ASSERT_FALSE(alertFromId("nope-1", k, i));
  TEST_ASSERT_FALSE(alertFromId("plate-hot", k, i));
  TEST_ASSERT_FALSE(alertFromId("plate-hot-0", k, i));
  TEST_ASSERT_FALSE(alertFromId("", k, i));
}

static void test_buzzer_patterns() {
  BuzzerPattern p;
  TEST_ASSERT_FALSE(p.tick(false, false, 0));
  TEST_ASSERT_TRUE(p.tick(false, true, 1000));
  TEST_ASSERT_FALSE(p.tick(false, true, 1200));
  TEST_ASSERT_FALSE(p.tick(false, true, 4 * MINUTE));
  TEST_ASSERT_TRUE(p.tick(false, true, 1000 + 5 * MINUTE));
  int changes = 0;
  bool last = false;
  for (uint32_t t = 0; t < 3000; t += 10) {
    const bool v = p.tick(true, false, HOUR + t);
    changes += v != last;
    last = v;
  }
  TEST_ASSERT_GREATER_THAN(15, changes);
  TEST_ASSERT_FALSE(p.tick(false, false, 2 * HOUR));
}

// ---- settings ----

static void test_defaults_are_valid() {
  Settings s;
  Setting which;
  TEST_ASSERT_NULL(s.problem(which));
  for (uint8_t i = 0; i < SETTING_COUNT; i++) {
    TEST_ASSERT_LESS_OR_EQUAL(15, strlen(SETTINGS[i].key));
    TEST_ASSERT_EQUAL(i, settingFromKey(SETTINGS[i].key));
  }
  TEST_ASSERT_EQUAL(SETTING_COUNT, settingFromKey("nope"));
}

static void test_bad_settings_are_refused() {
  Settings s;
  Setting which;
  s.put(PLATE_CAP, 109);
  TEST_ASSERT_NOT_NULL(s.problem(which));
  TEST_ASSERT_EQUAL(PLATE_CAP, which);
  s.reset();
  s.put(HEAT_ON, 49);
  TEST_ASSERT_NOT_NULL(s.problem(which));
  TEST_ASSERT_EQUAL(HEAT_OFF, which);
  s.reset();
  s.put(BATT_HIGH, NAN);
  TEST_ASSERT_NOT_NULL(s.problem(which));
  s.reset();
  s.put(AH_LIMIT, 0);
  TEST_ASSERT_NULL(s.problem(which));
  s.put(HEAT_ON, 0);  // 0 isn't "off" for this one
  TEST_ASSERT_NOT_NULL(s.problem(which));
}

// ---- WiFi ----

static void test_wifi_without_a_network_stays_in_setup() {
  WifiPolicy w;
  WifiInputs in;
  TEST_ASSERT_TRUE(w.begin(in, 0) == WifiAction::StartAp);
  for (uint32_t t = 0; t < 2 * HOUR; t += 1000) TEST_ASSERT_TRUE(w.tick(in, t) == WifiAction::None);
}

static void test_wifi_keeps_retrying_forever() {
  WifiPolicy w;
  WifiInputs in;
  in.haveNetwork = true;
  TEST_ASSERT_TRUE(w.begin(in, 0) == WifiAction::StartStation);
  int joins = 0, aps = 0, reboots = 0;
  for (uint32_t t = 1000; t < 24 * HOUR; t += 1000) {
    const WifiAction a = w.tick(in, t);
    joins += a == WifiAction::StartStation;
    aps += a == WifiAction::StartAp;
    reboots += a == WifiAction::Reboot;
  }
  TEST_ASSERT_GREATER_THAN(400, joins);
  TEST_ASSERT_GREATER_THAN(400, aps);
  TEST_ASSERT_EQUAL(1, reboots);
}

static void test_wifi_leaves_a_connected_phone_alone() {
  WifiPolicy w;
  WifiInputs in;
  in.haveNetwork = true;
  w.begin(in, 0);
  w.tick(in, 46000);
  TEST_ASSERT_TRUE(w.state() == WifiState::ApSetup);
  in.phoneOnAp = true;
  uint32_t t = 47000;
  for (; t < HOUR; t += 1000) TEST_ASSERT_TRUE(w.tick(in, t) == WifiAction::None);
  in.phoneOnAp = false;
  in.busy = true;
  bool joined = false;
  for (; t < HOUR + 2 * MINUTE; t += 1000) joined |= w.tick(in, t) == WifiAction::StartStation;
  TEST_ASSERT_TRUE(joined);
}

static void test_wifi_never_reboots_while_busy_or_in_ap_mode() {
  WifiPolicy w;
  WifiInputs in;
  in.haveNetwork = in.busy = true;
  w.begin(in, 0);
  for (uint32_t t = 1000; t < 3 * HOUR; t += 1000) TEST_ASSERT_FALSE(w.tick(in, t) == WifiAction::Reboot);
  in.busy = false;
  in.apOnly = true;
  TEST_ASSERT_TRUE(w.begin(in, 0) == WifiAction::StartAp);
  for (uint32_t t = 1000; t < 3 * HOUR; t += 1000) TEST_ASSERT_TRUE(w.tick(in, t) == WifiAction::None);
}

static void test_wifi_recovers_after_a_drop() {
  WifiPolicy w;
  WifiInputs in;
  in.haveNetwork = in.linkUp = true;
  w.begin(in, 0);
  w.tick(in, 1000);
  TEST_ASSERT_TRUE(w.state() == WifiState::Connected);
  in.linkUp = false;
  w.tick(in, 2000);
  TEST_ASSERT_TRUE(w.state() == WifiState::Connecting);
  TEST_ASSERT_TRUE(w.tick(in, 18000) == WifiAction::None);  // an attempt may still be running
  in.joinFailed = true;
  TEST_ASSERT_TRUE(w.tick(in, 18250) == WifiAction::None);
  in.joinFailed = false;
  TEST_ASSERT_TRUE(w.tick(in, 19250) == WifiAction::RetryJoin);
  TEST_ASSERT_TRUE(w.tick(in, 20500) == WifiAction::None);  // only one retry per failure
  in.linkUp = true;
  w.tick(in, 21000);
  TEST_ASSERT_TRUE(w.state() == WifiState::Connected);
}

// How long it tries before offering its own network, when every attempt fails after 3 s.
static uint32_t joinTime(bool heard, bool proven) {
  WifiPolicy w;
  WifiInputs in;
  in.haveNetwork = true;
  in.proven = proven;
  w.begin(in, 0);
  for (uint32_t t = 250; t < HOUR; t += 250) {
    in.joinFailed = t % 4000 == 3000;
    in.heard = in.joinFailed && heard;
    if (w.tick(in, t) == WifiAction::StartAp) return t;
  }
  return 0;
}

static void test_wifi_keeps_trying_a_network_that_refuses() {
  TEST_ASSERT_UINT32_WITHIN(1000, WifiPolicy::JOIN_HEARD_MS, joinTime(true, true));
  TEST_ASSERT_UINT32_WITHIN(1000, WifiPolicy::JOIN_MS, joinTime(false, true));  // out of range
  TEST_ASSERT_UINT32_WITHIN(1000, WifiPolicy::JOIN_MS, joinTime(true, false));  // maybe a wrong password
}

static void test_wifi_tries_the_previous_network_before_its_own() {
  WifiPolicy w;
  WifiInputs in;
  in.haveNetwork = in.havePrevious = true;
  w.begin(in, 0);
  TEST_ASSERT_FALSE(w.onPrevious());
  uint32_t t = 1000;
  for (; t <= WifiPolicy::JOIN_MS + 1000; t += 1000) {
    if (w.tick(in, t) == WifiAction::StartStation) break;
  }
  TEST_ASSERT_TRUE(w.onPrevious());  // the saved one gave up, so the previous one is next
  TEST_ASSERT_TRUE(w.state() == WifiState::Connecting);
  bool ap = false;
  for (t += 1000; t <= 2 * WifiPolicy::JOIN_MS + 3000 && !ap; t += 1000) ap = w.tick(in, t) == WifiAction::StartAp;
  TEST_ASSERT_TRUE(ap);  // then its own network
  TEST_ASSERT_FALSE(w.onPrevious());
  bool again = false;  // and later the saved one again
  for (; t < HOUR && !again; t += 1000) again = w.tick(in, t) == WifiAction::StartStation;
  TEST_ASSERT_TRUE(again);
  TEST_ASSERT_FALSE(w.onPrevious());
}

static void test_wifi_stays_on_the_previous_network_once_joined() {
  WifiPolicy w;
  WifiInputs in;
  in.haveNetwork = in.havePrevious = true;
  w.begin(in, 0);
  uint32_t t = 1000;
  for (; !w.onPrevious() && t < HOUR; t += 1000) w.tick(in, t);
  in.linkUp = true;
  w.tick(in, t);
  TEST_ASSERT_TRUE(w.state() == WifiState::Connected);
  TEST_ASSERT_TRUE(w.onPrevious());  // the caller swaps the two networks now
  w.previousJoined();
  for (t += 1000; t < 2 * HOUR; t += 1000) TEST_ASSERT_TRUE(w.tick(in, t) == WifiAction::None);
}

static void test_wifi_gives_up_on_a_stuck_attempt() {
  WifiPolicy w;
  WifiInputs in;
  in.haveNetwork = true;
  w.begin(in, 0);
  TEST_ASSERT_TRUE(w.tick(in, WifiPolicy::ATTEMPT_MS) == WifiAction::None);
  TEST_ASSERT_TRUE(w.tick(in, WifiPolicy::ATTEMPT_MS + 250) == WifiAction::RetryJoin);
}

static void test_wifi_moves_to_a_much_stronger_access_point() {
  RoamPolicy r;
  r.joined(1000);
  TEST_ASSERT_FALSE(r.timeToLook(-65, 30000));
  TEST_ASSERT_TRUE(r.timeToLook(-65, 31000));
  TEST_ASSERT_FALSE(r.shouldMove(-65, -58, 34000));  // not enough better
  TEST_ASSERT_FALSE(r.timeToLook(-65, 35000));
  TEST_ASSERT_TRUE(r.timeToLook(-65, 31000 + RoamPolicy::LOOK_MS));
  TEST_ASSERT_TRUE(r.shouldMove(-65, -49, 640000));
  // Even if the move didn't help, it waits an hour before looking again.
  TEST_ASSERT_TRUE(r.moving(645000));
  r.joined(645000);
  TEST_ASSERT_FALSE(r.moving(700000));
  TEST_ASSERT_FALSE(r.timeToLook(-65, 640000 + HOUR - 1000));
  TEST_ASSERT_TRUE(r.timeToLook(-65, 640000 + HOUR));
}

static void test_wifi_stays_put_on_a_good_signal() {
  RoamPolicy r;
  r.joined(0);
  for (uint32_t t = 0; t < 3 * HOUR; t += 1000) TEST_ASSERT_FALSE(r.timeToLook(-55, t));
}

// Runs a RouterCheck for a while with nothing getting through, and counts what it asks for.
struct Asked {
  int restarts = 0, reboots = 0;
};
static Asked silence(RouterCheck& r, uint32_t from, uint32_t to, bool busy = false) {
  Asked a;
  for (uint32_t t = from; t <= to; t += 1000) {
    const RouterAction x = r.tick(busy, t);
    a.restarts += x == RouterAction::RestartWifi;
    a.reboots += x == RouterAction::Reboot;
    if (x == RouterAction::RestartWifi) r.joined(true, t);  // it joins again, but it doesn't help
    if (x == RouterAction::Reboot) break;
  }
  return a;
}

static void test_router_silence_restarts_wifi_then_the_controller() {
  RouterCheck r;
  r.joined(false, 0);
  r.routerAnswered(1000);
  Asked a = silence(r, 2000, 1000 + RouterCheck::SILENT_MS - 1000);
  TEST_ASSERT_EQUAL(0, a.restarts + a.reboots);
  a = silence(r, 1000 + RouterCheck::SILENT_MS, 1000 + RouterCheck::SILENT_MS + 60000);
  TEST_ASSERT_EQUAL(1, a.restarts);
  TEST_ASSERT_EQUAL(0, a.reboots);
  a = silence(r, 370000, HOUR);
  TEST_ASSERT_EQUAL(0, a.restarts);
  TEST_ASSERT_EQUAL(1, a.reboots);
}

static void test_router_check_starts_over_once_wifi_works_again() {
  RouterCheck r;
  r.joined(false, 0);
  r.routerAnswered(1000);
  TEST_ASSERT_EQUAL(1, silence(r, 2000, 310000).restarts);
  r.routerAnswered(320000);
  const Asked a = silence(r, 321000, 320000 + RouterCheck::SILENT_MS + 1000);
  TEST_ASSERT_EQUAL(1, a.restarts);  // WiFi first again, not the controller
  TEST_ASSERT_EQUAL(0, a.reboots);
}

// First start, the controller's own network, and routers that ignore pings all look like this.
static void test_router_check_does_nothing_until_a_router_has_answered() {
  RouterCheck r;
  Asked a = silence(r, 0, 24 * HOUR);
  TEST_ASSERT_EQUAL(0, a.restarts + a.reboots);
  r.joined(false, 0);
  r.otherTraffic(1000);  // a browser opened the page, then went away
  a = silence(r, 2000, 24 * HOUR);
  TEST_ASSERT_EQUAL(0, a.restarts + a.reboots);
}

static void test_router_check_forgets_the_last_network() {
  RouterCheck r;
  r.joined(false, 0);
  r.routerAnswered(1000);
  r.joined(false, 60000);  // another network, whose router ignores pings
  const Asked a = silence(r, 61000, 24 * HOUR);
  TEST_ASSERT_EQUAL(0, a.restarts + a.reboots);
}

static void test_router_check_counts_other_traffic() {
  RouterCheck r;
  r.joined(false, 0);
  r.routerAnswered(1000);
  for (uint32_t t = 2000; t < 2 * HOUR; t += 1000) {  // the router is down, but another device still answers
    if (t % 30000 == 0) r.otherTraffic(t);
    TEST_ASSERT_TRUE(r.tick(false, t) == RouterAction::None);
  }
}

static void test_router_check_never_reboots_while_heating() {
  RouterCheck r;
  r.joined(false, 0);
  r.routerAnswered(1000);
  const Asked a = silence(r, 2000, 3 * HOUR, true);
  TEST_ASSERT_EQUAL(1, a.restarts);
  TEST_ASSERT_EQUAL(0, a.reboots);
}

static void test_router_check_working_needs_a_recent_answer() {
  RouterCheck r;
  TEST_ASSERT_FALSE(r.working(0));
  r.joined(false, 1000);
  TEST_ASSERT_FALSE(r.working(2000));  // joined isn't enough
  TEST_ASSERT_TRUE(r.timeToPing(2000));
  TEST_ASSERT_FALSE(r.timeToPing(3000));
  TEST_ASSERT_TRUE(r.timeToPing(2000 + RouterCheck::PING_EVERY_MS));
  r.routerAnswered(3000);
  TEST_ASSERT_TRUE(r.working(3000 + RouterCheck::RECENT_MS));
  TEST_ASSERT_FALSE(r.working(3000 + RouterCheck::RECENT_MS + 1));
}

static void test_wifi_rejoins_when_nothing_gets_through() {
  WifiPolicy w;
  WifiInputs in;
  in.haveNetwork = in.proven = true;
  w.begin(in, 0);
  in.linkUp = true;
  w.tick(in, 5000);
  TEST_ASSERT_TRUE(w.state() == WifiState::Connected);
  TEST_ASSERT_TRUE(w.rejoin(400000) == WifiAction::StartStation);
  TEST_ASSERT_TRUE(w.state() == WifiState::Connecting);
  w.tick(in, 405000);
  TEST_ASSERT_TRUE(w.state() == WifiState::Connected);
}

static void test_quietest_channel() {
  TEST_ASSERT_EQUAL(1, quietestChannel(nullptr, 0));
  const SeenNetwork crowded[] = {{1, -40}, {1, -70}, {8, -45}, {11, -80}};
  TEST_ASSERT_EQUAL(11, quietestChannel(crowded, 4));
  const SeenNetwork between[] = {{3, -50}, {11, -60}};
  TEST_ASSERT_EQUAL(11, quietestChannel(between, 2));
  const SeenNetwork faint[] = {{1, -90}, {6, -30}, {11, -50}};
  TEST_ASSERT_EQUAL(1, quietestChannel(faint, 3));
}

static void test_network_names_and_passwords() {
  TEST_ASSERT_NULL(badNetworkName("battery_heater"));
  TEST_ASSERT_NOT_NULL(badNetworkName(""));
  TEST_ASSERT_NOT_NULL(badNetworkName("123456789012345678901234567890123"));
  TEST_ASSERT_NOT_NULL(badNetworkName("a\nb"));
  TEST_ASSERT_NOT_NULL(badNetworkPassword("1234567"));
  TEST_ASSERT_NULL(badNetworkPassword("12345678"));
  TEST_ASSERT_NOT_NULL(badNetworkPassword(nullptr));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_warm_batteries_need_no_heat);
  RUN_TEST(test_colder_battery_starts_its_own_zone_only);
  RUN_TEST(test_heats_until_heat_off);
  RUN_TEST(test_plate_is_held_at_target);
  RUN_TEST(test_target_steps_up_to_the_cap);
  RUN_TEST(test_long_run_rests_then_tries_again);
  RUN_TEST(test_modes_and_limits_stop_heat);
  RUN_TEST(test_warm_battery_stops_zone);
  RUN_TEST(test_hot_plate_stops_zone_until_it_cools);
  RUN_TEST(test_one_battery_probe_lost_uses_the_other);
  RUN_TEST(test_both_battery_probes_lost_follows_neighbor);
  RUN_TEST(test_plate_probe_lost_copies_neighbor_pads);
  RUN_TEST(test_no_heat_without_a_battery_probe_or_plate_probe);
  RUN_TEST(test_copying_stops_when_own_battery_is_warm);
  RUN_TEST(test_never_follows_a_neighbor_that_is_not_normal);
  RUN_TEST(test_everything_lost_means_everything_off);
  RUN_TEST(test_loose_battery_probe_is_found_and_named);
  RUN_TEST(test_plate_that_never_warms_is_found);
  RUN_TEST(test_warm_plate_at_start_is_not_a_fault);
  RUN_TEST(test_loose_plate_probe_during_a_run_is_found);
  RUN_TEST(test_pads_that_lose_power_during_a_run_are_found);
  RUN_TEST(test_healthy_runs_are_never_called_runaway);
  RUN_TEST(test_stuck_heater_is_found);
  RUN_TEST(test_slow_warming_while_off_is_not_stuck);
  RUN_TEST(test_staying_cold_warning);
  RUN_TEST(test_heating_survives_clock_rollover);
  RUN_TEST(test_night_hours);
  RUN_TEST(test_night_lets_batteries_cool_to_the_limit);
  RUN_TEST(test_nightfall_ends_a_day_run);
  RUN_TEST(test_morning_warm_up_starts_in_time_and_keeps_going);
  RUN_TEST(test_night_keeps_the_safety_rules);
  RUN_TEST(test_night_cold_warning_uses_the_night_limit);
  RUN_TEST(test_fans_stage_by_air);
  RUN_TEST(test_fan_minimum_run);
  RUN_TEST(test_fans_without_air_probes);
  RUN_TEST(test_hot_battery_runs_fans);
  RUN_TEST(test_cooling_weak_alarm);
  RUN_TEST(test_amp_hour_limit);
  RUN_TEST(test_voltage_and_charge_limits);
  RUN_TEST(test_rolling_total_forgets_after_a_day);
  RUN_TEST(test_alert_is_listed_until_cleared);
  RUN_TEST(test_silence_is_per_alert);
  RUN_TEST(test_cleared_alert_comes_back_and_sounds);
  RUN_TEST(test_full_list_still_takes_urgent_alerts);
  RUN_TEST(test_alert_ids);
  RUN_TEST(test_buzzer_patterns);
  RUN_TEST(test_defaults_are_valid);
  RUN_TEST(test_bad_settings_are_refused);
  RUN_TEST(test_wifi_without_a_network_stays_in_setup);
  RUN_TEST(test_wifi_keeps_retrying_forever);
  RUN_TEST(test_wifi_leaves_a_connected_phone_alone);
  RUN_TEST(test_wifi_never_reboots_while_busy_or_in_ap_mode);
  RUN_TEST(test_wifi_recovers_after_a_drop);
  RUN_TEST(test_wifi_keeps_trying_a_network_that_refuses);
  RUN_TEST(test_wifi_tries_the_previous_network_before_its_own);
  RUN_TEST(test_wifi_stays_on_the_previous_network_once_joined);
  RUN_TEST(test_wifi_gives_up_on_a_stuck_attempt);
  RUN_TEST(test_wifi_moves_to_a_much_stronger_access_point);
  RUN_TEST(test_wifi_stays_put_on_a_good_signal);
  RUN_TEST(test_router_silence_restarts_wifi_then_the_controller);
  RUN_TEST(test_router_check_starts_over_once_wifi_works_again);
  RUN_TEST(test_router_check_does_nothing_until_a_router_has_answered);
  RUN_TEST(test_router_check_forgets_the_last_network);
  RUN_TEST(test_router_check_counts_other_traffic);
  RUN_TEST(test_router_check_never_reboots_while_heating);
  RUN_TEST(test_router_check_working_needs_a_recent_answer);
  RUN_TEST(test_wifi_rejoins_when_nothing_gets_through);
  RUN_TEST(test_quietest_channel);
  RUN_TEST(test_network_names_and_passwords);
  return UNITY_END();
}
