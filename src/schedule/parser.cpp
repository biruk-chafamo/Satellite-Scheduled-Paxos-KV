#include <fstream>
#include <sstream>
#include <utility>

#include "schedule/schedule.h"

namespace orbitkv {
namespace {

std::int64_t readNumber(std::istringstream& in, const char* name) {
  std::string token;
  if (!(in >> token)) throw ScheduleError(std::string("missing ") + name);
  std::size_t used = 0;
  std::int64_t value = 0;
  try {
    value = std::stoll(token, &used);
  } catch (const std::logic_error&) {
    used = 0;
  }
  if (used != token.size()) {
    throw ScheduleError(std::string(name) + " is not a number: '" + token + "'");
  }
  return value;
}

NodeId readNode(std::istringstream& in, const char* name) {
  const std::int64_t value = readNumber(in, name);
  // A value too large for NodeId becomes -1, which validation rejects.
  return value == static_cast<NodeId>(value) ? static_cast<NodeId>(value) : -1;
}

}  // namespace

Schedule Schedule::parse(const std::string& text) {
  std::vector<Window> windows;
  std::vector<Outage> outages;
  std::istringstream lines(text);
  std::string line;
  for (int number = 1; std::getline(lines, line); ++number) {
    std::istringstream in(line.substr(0, line.find('#')));
    std::string directive;
    if (!(in >> directive)) continue;
    try {
      // Braced initialisers evaluate left to right, matching the field order.
      if (directive == "window") {
        const Window window{readNode(in, "owner"), readNumber(in, "start"), readNumber(in, "end")};
        validateWindow(window, windows.empty() ? 0 : windows.back().end);
        windows.push_back(window);
      } else if (directive == "outage") {
        const Outage outage{readNode(in, "first node"), readNode(in, "second node"),
                            readNumber(in, "start"), readNumber(in, "end")};
        validateOutage(outage);
        outages.push_back(outage);
      } else {
        throw ScheduleError("unknown directive '" + directive + "'");
      }
      std::string extra;
      if (in >> extra) throw ScheduleError("unexpected text '" + extra + "'");
    } catch (const ScheduleError& e) {
      throw ScheduleError("line " + std::to_string(number) + ": " + e.what());
    }
  }
  return Schedule(std::move(windows), std::move(outages));
}

Schedule Schedule::load(const std::string& path) {
  std::ifstream file(path);
  if (!file) throw ScheduleError("cannot open schedule " + path);
  std::ostringstream text;
  text << file.rdbuf();
  try {
    return parse(text.str());
  } catch (const ScheduleError& e) {
    throw ScheduleError(path + ": " + e.what());
  }
}

}  // namespace orbitkv
