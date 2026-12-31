#include "web.h"

#include <LittleFS.h>
#include <Update.h>

#include <new>

#include "api.h"
#include "control.h"
#include "diag.h"
#include "display.h"
#include "events.h"
#include "firmware.h"
#include "heap_memory.h"
#include "lock.h"
#include "net.h"

namespace web {

namespace {

constexpr size_t MAX_BODY = 8192;
constexpr uint32_t MIN_FREE = 50000;   // normally about 130000 bytes
constexpr uint32_t MIN_BLOCK = 34000;  // the largest reply is 32 KB
// Uploads must carry this header. Another website open in the same browser can't add it.
constexpr char UPLOAD_HEADER[] = "X-Battery-Heater";
// The library drops a connection after 3 s without data, which a short WiFi stall can cause.
constexpr uint32_t UPLOAD_PAUSE_S = 30;
// HTTP Digest login for system-level changes: user name admin, the device password.
constexpr char LOGIN_USER[] = "admin";
constexpr char LOGIN_REALM[] = "battery heater";

bool loggedIn(AsyncWebServerRequest* r) {
  char password[64];
  net::copyPassword(password, sizeof password);
  const bool ok = password[0] && r->authenticate(LOGIN_USER, password, LOGIN_REALM, false);
  memset(password, 0, sizeof password);
  return ok;
}

bool memoryLow() { return memory::freeNow() < MIN_FREE || memory::largestBlock() < MIN_BLOCK; }

AsyncWebServer server(80);
volatile bool uiOk = false;

// Shown when the web files are missing, so they can still be uploaded.
const char RESCUE_PAGE[] PROGMEM =
    "<!doctype html><meta name=viewport content='width=device-width'><title>Battery heater</title>"
    "<style>body{background:#0b0b0b;color:#efefef;font:16px system-ui;padding:1rem}</style>"
    "<h1>Web files are missing</h1><p>The controller is running, but its web pages need to be uploaded. "
    "Choose littlefs.bin. It asks for the heater's password: user name admin.</p><input type=file id=f><button id=b>Upload</button><p id=m></p>"
    "<script>b.onclick=async()=>{if(!f.files[0])return;const d=new FormData();d.append('file',f.files[0]);"
    "m.textContent='Uploading...';await fetch('/api/login');const r=await fetch('/api/update?part=ui',{method:'POST',"
    "headers:{'X-Battery-Heater':'1'},body:d});m.textContent=await r.text()}</script>";

void mountUi() { uiOk = LittleFS.begin(false, "/littlefs", 8, "ui"); }

// Everything under /api/, in one place, so the first-time password rule can't be missed.
class ApiHandler : public AsyncWebHandler {
 public:
  bool canHandle(AsyncWebServerRequest* r) override { return r->url().startsWith("/api/") || r->url() == "/metrics"; }
  bool isRequestHandlerTrivial() override { return false; }

  void handleBody(AsyncWebServerRequest* r, uint8_t* data, size_t len, size_t index, size_t total) override {
    if (total > MAX_BODY) return;
    // Freed along with the request. The extra byte ends the text.
    if (!r->_tempObject) r->_tempObject = calloc(total + 1, 1);
    if (r->_tempObject && index + len <= total) memcpy(static_cast<uint8_t*>(r->_tempObject) + index, data, len);
  }

  void handleRequest(AsyncWebServerRequest* r) override {
    // Not the firmware check's own request, which never leaves the chip.
    if (r->client()->remoteIP() != r->client()->localIP()) net::heardOther();
    // Running out of memory restarts the controller, so refuse before that can happen.
    if (memoryLow()) return api::refuse(r);
    const uint32_t started = micros();
    // Other tasks, mostly WiFi, can still use up the memory while this one waits or works.
    try {
      answer(r);
    } catch (const std::bad_alloc&) {
      return api::refuse(r);
    }
    diag::request(micros() - started);  // includes waiting for the main loop
  }

 private:
  void answer(AsyncWebServerRequest* r) {
    const String path = r->url();
    StateLock lock;
    if (path == "/api/setup" && r->method() == HTTP_GET) {
      JsonDocument doc;
      doc["needed"] = !net::setupDone();
      doc["name"] = String(net::info().apName);
      return api::send(r, 200, doc);
    }
    const bool firstPassword = path == "/api/setup" && r->method() == HTTP_POST;
    // The setup page offers a list of networks to join.
    const bool looking = path == "/api/wifi/networks" || path == "/api/wifi/scan";
    if (!net::setupDone() && !firstPassword && !looking) return api::fail(r, 403, "Set the controller's WiFi password first");
    if (r->method() == HTTP_GET) {
      if (api::needsPassword(HTTP_GET, path, JsonObjectConst()) && !loggedIn(r)) {
        return r->requestAuthentication(LOGIN_REALM, true);
      }
      return api::handleGet(r, path);
    }
    if (r->method() != HTTP_POST && r->method() != HTTP_PUT) return api::fail(r, 405, "That isn't allowed here");
    // curl's first Digest try has no body. Ask for the login before checking the body, or it
    // gets "not valid JSON" and never sends the login. A stop with its body still needs none.
    if (!firstPassword && !r->_tempObject && api::mayNeedPassword(path) && !loggedIn(r)) {
      return r->requestAuthentication(LOGIN_REALM, true);
    }

    // Requiring JSON also stops other websites from sending commands through the browser.
    if (!r->contentType().startsWith(api::JSON_TYPE)) return api::fail(r, 415, "Send JSON");
    if (r->contentLength() > MAX_BODY) return api::fail(r, 413, "That's too much data");
    JsonDocument doc;
    const char* text = static_cast<const char*>(r->_tempObject);
    if (!text || deserializeJson(doc, text) || !doc.is<JsonObject>()) {
      return api::fail(r, 400, "That isn't valid JSON");
    }
    const JsonObject body = doc.as<JsonObject>();
    if (firstPassword) {
      if (net::setupDone()) return api::fail(r, 409, "The password is already set. Change it on the System page");
      // {"password": for the heater's own network, "network": and "networkPassword": one to join, if any}
      const char* password = body["password"] | "";
      const char* network = body["network"] | "";
      const char* why = badNetworkPassword(password);
      if (!why && *network) why = net::setTrailerNetwork(network, body["networkPassword"] | "");
      if (!why) why = net::setOwnNetwork(net::info().apName, password);
      if (!why) events::add("First-time setup done");
      return api::answer(r, why);
    }
    if (!firstPassword && api::needsPassword(r->method(), path, body) && !loggedIn(r)) {
      return r->requestAuthentication(LOGIN_REALM, true);
    }
    if (r->method() == HTTP_PUT) api::handlePut(r, path, body);
    else api::handlePost(r, path, body);
  }
};

// Firmware and web file uploads. One at a time. Only the web server's task uses this.
class UpdateHandler : public AsyncWebHandler {
 public:
  bool canHandle(AsyncWebServerRequest* r) override {
    if (r->url() != "/api/update" || r->method() != HTTP_POST) return false;
    r->addInterestingHeader(UPLOAD_HEADER);
    return true;
  }
  bool isRequestHandlerTrivial() override { return false; }

  void handleUpload(AsyncWebServerRequest* r, const String&, size_t index, uint8_t* data, size_t len,
                    bool final) override {
    if (index == 0 && !start(r)) return;
    if (owner_ != r || error_.length()) return;
    if (Update.write(data, len) != len) {
      error_ = Update.errorString();
      return;
    }
    if (r->contentLength()) display::setUpdatePercent((index + len) * 100ULL / r->contentLength());
    if (final) {
      complete_ = Update.end(true);
      if (!complete_) error_ = Update.errorString();
    }
  }

  void handleRequest(AsyncWebServerRequest* r) override {
    if (!net::setupDone()) return api::fail(r, 403, "Set the controller's WiFi password first");
    if (loginRefused_ == r) {
      loginRefused_ = nullptr;
      return r->requestAuthentication(LOGIN_REALM, true);
    }
    if (trialRefused_ == r) {
      trialRefused_ = nullptr;
      const firmware::Info f = firmware::info();
      return api::fail(r, 409, ("The new firmware is still being checked. Try again in " + String(f.secondsLeft) + " s").c_str());
    }
    // A first Digest try with no file never reaches start(): ask for the login, not "refused".
    if (owner_ != r && !loggedIn(r)) return r->requestAuthentication(LOGIN_REALM, true);
    if (owner_ != r) return api::fail(r, 400, "The update was refused");
    if (complete_) {
      finish(nullptr);
      return api::answer(r, nullptr);
    }
    const String why = error_.length() ? error_ : String("the file was incomplete");
    finish(why.c_str());
    api::fail(r, 400, ("The update failed: " + why).c_str());
  }

 private:
  bool start(AsyncWebServerRequest* r) {
    if (owner_ || !net::setupDone() || !r->hasHeader(UPLOAD_HEADER)) return false;
    if (!loggedIn(r)) {
      loginRefused_ = r;
      return false;
    }
    owner_ = r;
    error_ = "";
    complete_ = false;
    const bool ui = r->hasParam("part") && r->getParam("part")->value() == "ui";
    ui_ = ui;
    {
      StateLock lock;
      // Not while a new firmware is on trial: see firmware.h. The reply says why.
      if (firmware::onTrial()) {
        trialRefused_ = r;
        owner_ = nullptr;
        return false;
      }
      if (control::updating()) {  // one is already coming in from PlatformIO
        owner_ = nullptr;
        return false;
      }
      control::setUpdating(true);
      events::add("%s update started", ui ? "Web page" : "Firmware");
    }
    r->client()->setRxTimeout(UPLOAD_PAUSE_S);
    r->onDisconnect([this, r] {
      if (owner_ == r) finish("the connection dropped");
    });
    if (ui) {
      uiOk = false;
      LittleFS.end();
    }
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, ui ? U_SPIFFS : U_FLASH)) error_ = Update.errorString();
    return true;
  }

  void finish(const char* problem) {
    owner_ = nullptr;
    StateLock lock;
    if (!problem) {
      if (!ui_) firmware::updateInstalled();
      control::restartSoon("update finished");
      return;
    }
    Update.abort();
    events::add("Update failed: %s", problem);
    control::setUpdating(false);
    if (!uiOk) mountUi();
  }

  AsyncWebServerRequest* owner_ = nullptr;
  AsyncWebServerRequest* trialRefused_ = nullptr;
  AsyncWebServerRequest* loginRefused_ = nullptr;
  bool ui_ = false;
  bool complete_ = false;
  String error_;
};

// The pages. Until a password is set, there's only the setup page.
class PageHandler : public AsyncWebHandler {
 public:
  bool canHandle(AsyncWebServerRequest* r) override { return r->method() == HTTP_GET; }

  void handleRequest(AsyncWebServerRequest* r) override {
    if (memoryLow()) return api::refuse(r);
    try {
      sendPage(r);
    } catch (const std::bad_alloc&) {
      api::refuse(r);
    }
  }

 private:
  void sendPage(AsyncWebServerRequest* r) {
    String path = r->url();
    const bool isPage = path == "/" || path.endsWith(".html");
    if (isPage) path = net::setupDone() ? "/index.html" : "/setup.html";
    const char* type = path.endsWith(".html")  ? "text/html"
                       : path.endsWith(".js")  ? "text/javascript"
                       : path.endsWith(".css") ? "text/css"
                       : path.endsWith(".svg") ? "image/svg+xml"
                                               : nullptr;
    if (type && uiOk && (LittleFS.exists(path + ".gz") || LittleFS.exists(path))) {
      AsyncWebServerResponse* res = r->beginResponse(LittleFS, path, type);
      // Links carry a code that changes with every update, so those files never go out of date.
      res->addHeader("Cache-Control", !isPage && r->hasParam("v") ? "public, max-age=31536000, immutable" : "no-cache");
      res->addHeader("X-Frame-Options", "DENY");  // no other site may wrap this page
      r->send(res);
    } else if (isPage) {
      r->send_P(200, "text/html", RESCUE_PAGE);
    } else {
      r->send(404, "text/plain", "Not found");
    }
  }
};

}  // namespace

void stopPages() { uiOk = false; }

void startPages() {
  if (uiOk) return;
  LittleFS.end();
  mountUi();
}

void begin() {
  mountUi();
  if (!uiOk) Serial.println("[Web] the web files are missing; upload them with: pio run -t uploadfs");
  server.addHandler(new UpdateHandler());
  server.addHandler(new ApiHandler());
  server.addHandler(new PageHandler());
  server.begin();
  Serial.println("[Web] ready");
}

}  // namespace web
