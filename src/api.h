// What each API call does. The list is in docs/DESIGN.md, "API". The caller holds
// StateLock, and has already checked that a password is set.
#pragma once
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>

namespace api {

constexpr char JSON_TYPE[] = "application/json";

// Whether a request needs the device password: every system-level change does. Readings,
// stopping an output, and silencing an alarm never do. Design: docs/DESIGN.md, "Device password".
bool needsPassword(WebRequestMethodComposite method, const String& path, JsonObjectConst body);
// For a POST or PUT that arrived without a body: false only where no body could need the password.
bool mayNeedPassword(const String& path);

void handleGet(AsyncWebServerRequest* r, const String& path);
void handlePut(AsyncWebServerRequest* r, const String& path, JsonObject body);
void handlePost(AsyncWebServerRequest* r, const String& path, JsonObject body);

void send(AsyncWebServerRequest* r, int code, const JsonDocument& doc);
void fail(AsyncWebServerRequest* r, int code, const char* why);
// nullptr means it worked.
void answer(AsyncWebServerRequest* r, const char* why);
// Memory is too low to answer: sends a bare 503 without allocating a reply.
void refuse(AsyncWebServerRequest* r);

// Checks a settings backup, and applies it if asked. Lists the changes and problems in
// result, and returns an HTTP code: 200 means it was usable.
int restore(JsonObject backup, bool apply, JsonDocument& result);

}  // namespace api
