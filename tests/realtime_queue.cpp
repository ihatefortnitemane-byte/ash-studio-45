#include "Engine.hpp"
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <thread>
using namespace ash;
struct Command { uint32_t type=0; int32_t target=0; double value=0; };
int main() {
 SpscCommandQueue<Command, 8> q;
 Command out{};
 assert(q.empty());
 for (uint32_t i=0; i<7; ++i) assert(q.push(Command{i, int32_t(i*2), double(i)+.5}));
 assert(!q.push(Command{99,0,0})); // bounded: never overwrites unread commands
 for (uint32_t i=0; i<7; ++i) {
  assert(q.pop(out));
  assert(out.type==i && out.target==int32_t(i*2) && out.value==double(i)+.5);
 }
 assert(!q.pop(out) && q.empty());
 // Wrap-around must preserve FIFO order.
 for (int round=0; round<20; ++round) {
  assert(q.push(Command{uint32_t(round),round,double(round)}));
  assert(q.pop(out) && out.type==uint32_t(round));
 }
 // Stress the intended one-producer/one-consumer use and detect lost/reordered data.
 constexpr uint32_t count=500000;
 SpscCommandQueue<Command, 1024> concurrent;
 std::atomic<bool> failed{false};
 std::thread producer([&] {
  for (uint32_t i=0;i<count;) {
   if (concurrent.push(Command{i,0,0})) ++i;
   else std::this_thread::yield();
  }
 });
 std::thread consumer([&] {
  uint32_t expected=0;
  while (expected<count) {
   Command c;
   if (!concurrent.pop(c)) { std::this_thread::yield(); continue; }
   if (c.type!=expected) failed=true;
   ++expected;
  }
 });
 producer.join(); consumer.join();
 assert(!failed.load());
 assert(concurrent.empty());
 std::cout << "SPSC command queue FIFO, capacity, wrap-around and concurrency passed\n";
}
