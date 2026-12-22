#include <cassert>
#include <memory>
#include "../../recovery_ui/page_hold.h"
#include <fstream>
#include <iostream>
#include "recovery_ui/lab_ui.h"
#include "recovery_ui/lab_request.h"

int main() {
  lab_ui::Page p;
  p.title = "Install \"zip\"\n";
  p.more_below = true;
  p.Add("row:3", "A\\B\t魚", 113, 514, 700, 173, true, false);
  auto save = [&]() { return lab_ui::Serve("ui.req", "ui.json", [&]() { return p.Json(); }); };
  assert(!save());
  std::ofstream("ui.req") << "";
#ifdef K4_LAB_UI
  std::ofstream("ui.json") << "stale";
  bool pending = false;
  assert(lab_ui::Serve("ui.req", "ui.json", [&] { pending = lab_ui::Pending("ui.req"); return p.Json(); }));
  page_hold::PageHold<int> hold;
  auto menu = std::make_unique<int>(1);
  hold.Leave(&menu);
  page_hold::PageHold<int>::Draw outer(hold, &menu), nested(hold, &menu);
  std::cerr << "request live until reply=" << pending << " held during nested draw=" << hold.held() << "\n";
  assert(pending && hold.held());
  std::ofstream("ui.req") << "";
  assert(save() && !save());
  assert(!std::ifstream("ui.req"));
  std::ifstream input("ui.json");
  std::string got((std::istreambuf_iterator<char>(input)), {});
  assert(got == p.Json());
  std::cout << got;
  assert(symlink("ui.json", "ui.req") == 0);
  assert(!save());
#else
  assert(!save() && !std::ifstream("ui.json"));
#endif
}
