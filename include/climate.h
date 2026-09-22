#pragma once
// The room's climate, from the SHTC3 inside the frame. Pure, so the corrections and the heat
// index are pinned by `make test`.
//
// The sensor sits beside the ESP32, the power chip and the panel driver, and reads warmer than
// the room around the frame. One constant turns its temperature into the room's, and humidity
// follows through the dew point: the air holds the same water, so the same dew point at a lower
// temperature is a higher relative humidity. The raw readings stay recoverable from the room
// values, because the only thing between them is this constant.

#include <cmath>

namespace inkwall {

// Measured on the frame itself, not against another instrument: switched off for two hours it
// cools to the room, and the reading it takes on waking, before WiFi starts, is the room. Warming
// back up under normal operation added 1.6 °C over the next two hours, most of it in the first
// twenty minutes. The vendor's 4.0 was never close.
constexpr float kSensorWarmthC = 1.6f;

struct Climate {
  float room_c;
  float room_rh;
  float heat_index_c;
};

namespace climate_detail {

// Magnus coefficients (Sonntag 1990), good to a fraction of a percent across indoor range.
constexpr float kA = 17.62f;
constexpr float kB = 243.12f;

inline float c_to_f(float c) { return c * 9.0f / 5.0f + 32.0f; }
inline float f_to_c(float f) { return (f - 32.0f) * 5.0f / 9.0f; }

}  // namespace climate_detail

// Relative humidity of the same air, same dew point, at another temperature.
inline float rh_at(float rh, float from_c, float to_c) {
  using namespace climate_detail;
  const float v = rh * std::exp(kA * from_c / (kB + from_c) - kA * to_c / (kB + to_c));
  return v < 0.0f ? 0.0f : (v > 100.0f ? 100.0f : v);
}

// The US National Weather Service heat index: Steadman's simple formula below about 80 °F, the
// Rothfusz regression with its two humidity adjustments above. Indoors it mostly equals the air
// temperature; it earns its place in summer heat.
inline float heat_index_c(float c, float rh) {
  using namespace climate_detail;
  const float t = c_to_f(c);
  const float simple = 0.5f * (t + 61.0f + (t - 68.0f) * 1.2f + rh * 0.094f);
  if ((simple + t) / 2.0f < 80.0f) return f_to_c(simple);

  float hi = -42.379f + 2.04901523f * t + 10.14333127f * rh - 0.22475541f * t * rh -
             0.00683783f * t * t - 0.05481717f * rh * rh + 0.00122874f * t * t * rh +
             0.00085282f * t * rh * rh - 0.00000199f * t * t * rh * rh;
  if (rh < 13.0f && t >= 80.0f && t <= 112.0f) {
    hi -= (13.0f - rh) / 4.0f * std::sqrt((17.0f - std::fabs(t - 95.0f)) / 17.0f);
  } else if (rh > 85.0f && t >= 80.0f && t <= 87.0f) {
    hi += (rh - 85.0f) / 10.0f * ((87.0f - t) / 5.0f);
  }
  return f_to_c(hi);
}

inline Climate room_climate(float sensor_c, float sensor_rh, float warmth_c = kSensorWarmthC) {
  const float room_c = sensor_c - warmth_c;
  const float room_rh = rh_at(sensor_rh, sensor_c, room_c);
  return {room_c, room_rh, heat_index_c(room_c, room_rh)};
}

}  // namespace inkwall
