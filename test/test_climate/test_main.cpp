// The room climate the frame reports. The heat index is checked against the National Weather
// Service's published table, not against this implementation's own arithmetic.

#include <unity.h>

#include "climate.h"

using namespace inkwall;

void setUp(void) {}
void tearDown(void) {}

static void the_warmth_correction_is_subtracted_from_the_sensor(void) {
  const Climate c = room_climate(25.0f, 40.0f, 4.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 21.0f, c.room_c);
}

// Cooler air with the same water in it is more humid. From saturation vapour pressures
// (31.67 hPa at 25 °C, 24.87 hPa at 21 °C), 40% at 25 °C is 50.9% at 21 °C.
static void humidity_follows_the_dew_point_to_the_room_temperature(void) {
  const Climate c = room_climate(25.0f, 40.0f, 4.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.3f, 50.9f, c.room_rh);
}

static void no_correction_leaves_humidity_unchanged(void) {
  const Climate c = room_climate(22.0f, 47.0f, 0.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 22.0f, c.room_c);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 47.0f, c.room_rh);
}

static void corrected_humidity_never_passes_saturation(void) {
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f, room_climate(25.0f, 95.0f, 4.0f).room_rh);
}

// NWS table: 90 °F at 50% reads 95 °F; at 70%, 106 °F.
static void heat_index_matches_the_nws_table_in_the_heat(void) {
  TEST_ASSERT_FLOAT_WITHIN(0.6f, 35.0f, heat_index_c(32.22f, 50.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.6f, 41.1f, heat_index_c(32.22f, 70.0f));
}

// Below about 80 °F the simple formula applies and stays close to the air temperature.
static void heat_index_is_near_the_air_temperature_indoors(void) {
  TEST_ASSERT_FLOAT_WITHIN(0.3f, 20.5f, heat_index_c(21.0f, 50.0f));
}

// Very dry heat reads cooler than the thermometer; very humid moderate heat reads warmer.
static void the_humidity_adjustments_push_the_right_way(void) {
  TEST_ASSERT_TRUE(heat_index_c(37.8f, 10.0f) < 37.8f);
  TEST_ASSERT_TRUE(heat_index_c(29.4f, 90.0f) > heat_index_c(29.4f, 85.0f));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(the_warmth_correction_is_subtracted_from_the_sensor);
  RUN_TEST(humidity_follows_the_dew_point_to_the_room_temperature);
  RUN_TEST(no_correction_leaves_humidity_unchanged);
  RUN_TEST(corrected_humidity_never_passes_saturation);
  RUN_TEST(heat_index_matches_the_nws_table_in_the_heat);
  RUN_TEST(heat_index_is_near_the_air_temperature_indoors);
  RUN_TEST(the_humidity_adjustments_push_the_right_way);
  return UNITY_END();
}
