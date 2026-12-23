// Runs the Cloud Screen code on a PC: feeds it a cloud reply (JSON), opens a page and saves the picture.
#define LGFX_USE_V1
#include "../../src/viewer/viewer.cpp"
SerialT Serial; EspT ESP; WiFiT WiFi; HttpUpT httpUpdate;
static unsigned long NOW = 5000000;
unsigned long millis() { return NOW; }
void delay(unsigned long ms) { NOW += ms; }
static long monkey = 0;
static bool calm = false;
static void monkeyStep();
void vTaskDelay(int ms) { NOW += ms; if (monkey > 0) monkeyStep(); }
uint32_t esp_random() { return 12345; }
static void save(const char *fn) {
  FILE *f = fopen(fn, "wb"); fprintf(f, "P6 480 320 255\n");
  for (int y = 0; y < 320; y++) for (int x = 0; x < 480; x++) { auto c = tft.readPixelRGB(x, y); uint8_t b[3] = {c.r, c.g, c.b}; fwrite(b, 3, 1, f); }
  fclose(f);
}
static std::vector<std::string> pool;
static void load(const std::string &fn) {
  std::string js; FILE *f = fopen(fn.c_str(), "r"); char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) js.append(b, n); fclose(f);
  DynamicJsonDocument d(200000); deserializeJson(d, js); parseSync(d);
  if (!d["hist"].isNull()) { DynamicJsonDocument h(100000); h.set(d["hist"]); parseHist(h, M.f.id, rand() % 2 ? 24 : 6); }
}
static void monkeyStep() { // random taps, data changing under the pages, screen sleeping: nothing may crash
  if (--monkey <= 0) throw 1;
  if (calm) return;
  int r = rand() % 100;
  if (r < 35) { tft.tx = rand() % 480; tft.ty = rand() % 5 ? rand() % 320 : 290; } else tft.tx = -1;
  if (r == 50 && !pool.empty()) load(pool[rand() % pool.size()]);
  if (r == 51) netToast = "ทดสอบ";
  if (r == 52) { M.h.loading = histWanted = false; }
  if (r == 53) otaPct = rand() % 3 ? -1 : rand() % 100;
  if (r == 54) otaPct = -1;
  if (r == 55) NOW += 60000 * (rand() % 12);
}
// line of the script: name json focus page theme lang [key=value ...]
int main(int argc, char **argv) {
  FILE *in = fopen(argv[1], "r"); char ln[2000];
  mx = nullptr; netLoad(); tft.init(); fontsInit();
  if (argc > 3) { // sim files.txt out monkeySteps
    while (fgets(ln, sizeof ln, in)) { std::string t = strtok(ln, "\n"); pool.push_back(t); }
    srand(argc > 4 ? atoi(argv[4]) : 1); monkey = atol(argv[3]);
    try { uiTask(nullptr); } catch (int) { printf("monkey ok\n"); }
    save((std::string(argv[2]) + "/monkey.ppm").c_str());
    return 0;
  }
  while (fgets(ln, sizeof ln, in)) {
    std::vector<std::string> a; char *t = strtok(ln, " \n"); while (t) { a.push_back(t); t = strtok(nullptr, " \n"); }
    if (a.size() < 6 || a[0][0] == '#') continue;
    M = Model(); overlay = OV_NONE; dlg = Confirm(); alarmText = ""; toastUntil = 0; bigMode = false; evOn = sceneOn = batOn = false; ctlSub = 0; gSel = -1; allPage = 0; pPage = 0; packSel = -1; gMetric = 0; devPage = 0;
    NOW += 20000;
    for (auto &q : pendSet) q = false;
    dcfg.theme = a[4] == "day" ? 1 : 2; dcfg.lang = a[5] == "en";
    int page = atoi(a[3].c_str()), frames = 0; std::string kb, film; int push = -1; bool splashOnly = false; int ota = -1;
    if (a[1] != "-") {
      std::string js; FILE *f = fopen(a[1].c_str(), "r"); char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) js.append(b, n); fclose(f);
      DynamicJsonDocument d(200000); auto e = deserializeJson(d, js); if (e) { printf("json %s\n", e.c_str()); return 1; }
      if (a[2] != "-") { for (JsonObject o : d["devs"].as<JsonArray>()) if (std::string(o["n"] | "") .find(a[2]) != std::string::npos) d["focus"] = o["id"]; }
      parseSync(d); focusId = M.f.id;
      if (!d["hist"].isNull()) { DynamicJsonDocument h(100000); h.set(d["hist"]); parseHist(h, M.f.id, 24); gRange = 1; }
    } else M.status = "waiting for pairing";
    for (size_t i = 6; i < a.size(); i++) {
      auto e = a[i].find('='); std::string k = a[i].substr(0, e), v = a[i].substr(e + 1); int n = atoi(v.c_str());
      if (k == "sub") ctlSub = n; else if (k == "frames") frames = n; else if (k == "big") bigMode = n; else if (k == "pp") pPage = n; else if (k == "pack") packSel = n;
      else if (k == "metric") gMetric = n; else if (k == "ov") overlay = Overlay(n); else if (k == "alarm") dcfg.lowSoc = n; else if (k == "film") film = v; else if (k == "gsel") gSel = n;
      else if (k == "pend") { pend[n] = pVal(M.f, n) + pInfo(M.f, n).step * 5; pendSet[n] = true; } else if (k == "ask") push = n; else if (k == "splash") splashOnly = true; else if (k == "ota") ota = n; else if (k == "toast") showToast(whyNot(v.c_str()));
    }
    themeApply(dcfg.theme == 2); tft.fillScreen(C_BG);
    if (splashOnly || ota >= 0) {
      otaPct = ota; calm = true; monkey = splashOnly ? 75 : 5000; // part of the start logo / past it
      try { uiTask(nullptr); } catch (int) {}
      otaPct = -1; calm = false; monkey = 0;
      save((std::string(argv[2]) + "/" + a[0] + ".ppm").c_str());
      continue;
    }
    evalAlarm(M);
    if (page == 9) { tft.fillScreen(C_BG); }
    clearContent(); tabs(page); allKey = homeKey = cellsKey = graphKey = ctlKey = setupKey = ovKey = "";
    M.h.at = millis(); header(M, page);
    if (overlay == OV_WIFI) wifiOverlayDraw(true); else if (overlay == OV_PAIR) pairOverlayDraw(M, true); else if (overlay == OV_KB) { kbSsid = "MyHome_5G"; kbText = "secret12"; kbDraw(); }
    else switch (page) { case P_ALL: allPageDraw(M, true); break; case P_HOME: homePage(M, true); break; case P_CELLS: cellsPage(M, true); break; case P_GRAPH: graphPage(M, true); break; case P_CTRL: ctlPage(M, true); break; default: setupPage(true); }
    if (push >= 0) ctlTouch(M, push / 1000, push % 1000);
    for (int i = 0; i < std::max(frames, 0); i++) {
      NOW += 45; if (evOn) evTick(); else if (sceneOn) sceneTick(); else batTick(focusDev(M));
      if (!film.empty()) { char fn[200]; snprintf(fn, sizeof fn, "%s/%s_%03d.ppm", argv[2], film.c_str(), i); save(fn); }
    }
    save((std::string(argv[2]) + "/" + a[0] + ".ppm").c_str());
  }
  return 0;
}
