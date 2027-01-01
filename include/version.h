#pragma once
#ifdef ROLLBACK_TEST_NO_WIFI
constexpr char FIRMWARE_VERSION[] = "0.2.26-no-wifi";
#else
constexpr char FIRMWARE_VERSION[] = "0.2.26";
#endif
