#pragma once

#include <cstddef>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>

#include "core/types.h"

namespace orbitkv {

// An op together with the ballot it was accepted under.
struct AcceptedValue {
  Ballot ballot;
  Op op;
  friend bool operator==(const AcceptedValue&, const AcceptedValue&) = default;
};

struct Prepare {
  static constexpr std::string_view kName = "Prepare";
  Slot slot = 0;
  Ballot ballot;
  friend bool operator==(const Prepare&, const Prepare&) = default;
};

struct Promise {
  static constexpr std::string_view kName = "Promise";
  Slot slot = 0;
  Ballot ballot;
  std::optional<AcceptedValue> accepted;
  friend bool operator==(const Promise&, const Promise&) = default;
};

// Answers a Prepare or an Accept for `ballot`; `promised` is the ballot that blocked it.
struct Reject {
  static constexpr std::string_view kName = "Reject";
  Slot slot = 0;
  Ballot ballot;
  Ballot promised;
  friend bool operator==(const Reject&, const Reject&) = default;
};

struct Accept {
  static constexpr std::string_view kName = "Accept";
  Slot slot = 0;
  Ballot ballot;
  Op op;
  friend bool operator==(const Accept&, const Accept&) = default;
};

struct Accepted {
  static constexpr std::string_view kName = "Accepted";
  Slot slot = 0;
  Ballot ballot;
  friend bool operator==(const Accepted&, const Accepted&) = default;
};

struct Decided {
  static constexpr std::string_view kName = "Decided";
  Slot slot = 0;
  Op op;
  friend bool operator==(const Decided&, const Decided&) = default;
};

struct ClientRequest {
  static constexpr std::string_view kName = "ClientRequest";
  Op op;
  friend bool operator==(const ClientRequest&, const ClientRequest&) = default;
};

struct ClientReply {
  static constexpr std::string_view kName = "ClientReply";
  NodeId client = 0;
  std::int64_t seq = 0;
  std::string value;
  friend bool operator==(const ClientReply&, const ClientReply&) = default;
};

// The replica does not own the current window; `owner` is the node it believes does.
struct Redirect {
  static constexpr std::string_view kName = "Redirect";
  NodeId client = 0;
  std::int64_t seq = 0;
  NodeId owner = 0;
  friend bool operator==(const Redirect&, const Redirect&) = default;
};

// Asks a peer for the decisions it knows, starting at `slot`.
struct CatchUp {
  static constexpr std::string_view kName = "CatchUp";
  Slot slot = 0;
  friend bool operator==(const CatchUp&, const CatchUp&) = default;
};

using Message = std::variant<Prepare, Promise, Reject, Accept, Accepted, Decided, ClientRequest,
                             ClientReply, Redirect, CatchUp>;

inline constexpr std::size_t kNumMessageTypes = std::variant_size_v<Message>;

// Combines lambdas into one visitor for std::visit.
template <class... Fs>
struct Overloaded : Fs... {
  using Fs::operator()...;
};
template <class... Fs>
Overloaded(Fs...) -> Overloaded<Fs...>;

inline std::ostream& operator<<(std::ostream& os, const Message& message) {
  std::visit([&os](const auto& m) { os << m.kName << '{'; }, message);
  std::visit(Overloaded{
                 [&](const Prepare& m) { os << "slot=" << m.slot << " ballot=" << m.ballot; },
                 [&](const Promise& m) {
                   os << "slot=" << m.slot << " ballot=" << m.ballot << " accepted=";
                   if (m.accepted) {
                     os << m.accepted->ballot << ':' << m.accepted->op;
                   } else {
                     os << "none";
                   }
                 },
                 [&](const Reject& m) {
                   os << "slot=" << m.slot << " ballot=" << m.ballot << " promised=" << m.promised;
                 },
                 [&](const Accept& m) {
                   os << "slot=" << m.slot << " ballot=" << m.ballot << " op=" << m.op;
                 },
                 [&](const Accepted& m) { os << "slot=" << m.slot << " ballot=" << m.ballot; },
                 [&](const Decided& m) { os << "slot=" << m.slot << " op=" << m.op; },
                 [&](const ClientRequest& m) { os << "op=" << m.op; },
                 [&](const ClientReply& m) {
                   os << "client=" << m.client << " seq=" << m.seq << " value=" << m.value;
                 },
                 [&](const Redirect& m) {
                   os << "client=" << m.client << " seq=" << m.seq << " owner=" << m.owner;
                 },
                 [&](const CatchUp& m) { os << "slot=" << m.slot; },
             },
             message);
  return os << '}';
}

inline std::string toString(const Message& message) {
  std::ostringstream os;
  os << message;
  return os.str();
}

}  // namespace orbitkv
