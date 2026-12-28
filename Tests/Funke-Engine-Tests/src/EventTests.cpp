#include <doctest/doctest.h>

#include "Utils/Event.hpp"
#include "Events/EventBus.hpp"
#include "Events/ScenePostStartEvent.hpp"

#include <chrono>
#include <future>
#include <memory>
#include <thread>
#include <stdexcept>
#include <string>
#include <vector>

using namespace Funke;

namespace Funke {
	struct EventBusTestAccess {
		static void Publish(EventBus& bus) {
			ScenePostStartEvent event("Event regression");
			bus.Publish(event);
		}
	};
}

TEST_CASE("Backlog EventBus keeps callback state through nested dispatch and subscription changes") {
	EventBus bus;
	std::vector<int> calls;
	EventId self, later;
	self = bus.Subscribe([&, count = 0](FunkeEvent&) mutable {
		calls.push_back(++count);
		if (count == 1) {
			for (int i = 0; i < 64; ++i) bus.Subscribe([](FunkeEvent&) {});
			bus.Unsubscribe(later);
			EventBusTestAccess::Publish(bus);
		} else {
			bus.Unsubscribe(self);
		}
	});
	later = bus.Subscribe([&](FunkeEvent&) { calls.push_back(99); });
	EventBusTestAccess::Publish(bus);
	EventBusTestAccess::Publish(bus);
	CHECK(calls == std::vector<int>{1, 2});
}

TEST_CASE("Backlog EventBus clears listeners and recovers ownership after a throwing callback") {
	EventBus bus;
	auto owner = std::make_shared<int>(7);
	std::weak_ptr<int> lifetime = owner;
	int calls = 0;
	bus.Subscribe([&, owner](FunkeEvent&) {
		bus.Clear();
		CHECK_FALSE(lifetime.expired());
		bus.Subscribe([&](FunkeEvent&) { ++calls; });
		throw std::runtime_error("expected callback failure");
	});
	owner.reset();
	bus.Subscribe([&](FunkeEvent&) { calls += 100; });
	CHECK_THROWS_AS(EventBusTestAccess::Publish(bus), std::runtime_error);
	CHECK(lifetime.expired());
	EventBusTestAccess::Publish(bus);
	CHECK(calls == 1);
	bus.Clear();
	EventBusTestAccess::Publish(bus);
	CHECK(calls == 1);
}

TEST_CASE("A subscribed handler fires on Invoke with the right argument") {
	Event<int> event;

	int received = 0;
	int callCount = 0;
	event.Add([&](int value) {
		received = value;
		++callCount;
	});

	CHECK(event.HasListeners());

	event.Invoke(7);

	CHECK(callCount == 1);
	CHECK(received == 7);
}

TEST_CASE("Multiple handlers all fire on a single Invoke") {
	Event<int> event;

	int sum = 0;
	int hits = 0;
	event.Add([&](int value) { sum += value; ++hits; });
	event.Add([&](int value) { sum += value * 10; ++hits; });
	event.Add([&](int) { ++hits; });

	event.Invoke(3);

	CHECK(hits == 3);
	CHECK(sum == 3 + 30);
}

TEST_CASE("Invoke forwards multiple arguments to handlers") {
	Event<int, const std::string&> event;

	int gotNumber = 0;
	std::string gotText;
	event.Add([&](int n, const std::string& text) {
		gotNumber = n;
		gotText = text;
	});

	event.Invoke(42, std::string("hello"));

	CHECK(gotNumber == 42);
	CHECK(gotText == "hello");
}

TEST_CASE("A zero-argument event invokes its handler") {
	Event<> event;

	int calls = 0;
	event.Add([&]() { ++calls; });

	event.Invoke();
	event.Invoke();

	CHECK(calls == 2);
}

TEST_CASE("Remove with a valid id stops that handler from firing") {
	Event<int> event;

	int aCalls = 0;
	int bCalls = 0;
	EventId aId = event.Add([&](int) { ++aCalls; });
	event.Add([&](int) { ++bCalls; });

	CHECK(event.Remove(aId));

	event.Invoke(1);

	CHECK(aCalls == 0);
	CHECK(bCalls == 1);
}

TEST_CASE("Remove returns false for an id that is not registered") {
	Event<int> event;

	event.Add([&](int) {});

	const EventId bogus = EventId(999999);
	CHECK_FALSE(event.Remove(bogus));
}

TEST_CASE("Add hands out distinct ids") {
	Event<int> event;

	EventId first = event.Add([&](int) {});
	EventId second = event.Add([&](int) {});

	CHECK_FALSE(first == second);
}

TEST_CASE("Clear removes every listener") {
	Event<int> event;

	int calls = 0;
	event.Add([&](int) { ++calls; });
	event.Add([&](int) { ++calls; });

	CHECK(event.HasListeners());
	event.Clear();
	CHECK_FALSE(event.HasListeners());

	event.Invoke(1);

	CHECK(calls == 0);
}

TEST_CASE("HasListeners reflects the current subscription state") {
	Event<int> event;

	CHECK_FALSE(event.HasListeners());

	EventId id = event.Add([&](int) {});
	CHECK(event.HasListeners());

	event.Remove(id);
	CHECK_FALSE(event.HasListeners());
}

TEST_CASE("HasListeners inside nested dispatch does not relock behind a waiting writer") {
	using namespace std::chrono_literals;
	// Shared lifetime allows the timeout to fail the test without joining a deadlocked worker.
	struct State {
		Event<int> First, Other;
		std::promise<void> Entered, Removing;
		std::promise<bool> Invoked, Removed;
	};
	auto state = std::make_shared<State>();
	auto id = state->First.Add([s = state.get()](int depth) {
		if (!depth) {
			s->Entered.set_value();
			s->Removing.get_future().wait();
			std::this_thread::sleep_for(10ms);
			s->First.Invoke(1);
		}
		if (!s->First.HasListeners() || s->Other.HasListeners()) throw std::runtime_error("incorrect listener state");
	});
	auto invoked = state->Invoked.get_future(), removed = state->Removed.get_future();
	std::thread([state] {
		try {
			state->First.Invoke(0);
			state->Invoked.set_value(true);
		} catch (...) { state->Invoked.set_value(false); }
	}).detach();
	std::thread([state, id] {
		state->Entered.get_future().wait();
		state->Removing.set_value();
		state->Removed.set_value(state->First.Remove(id));
	}).detach();
	REQUIRE(invoked.wait_for(3s) == std::future_status::ready);
	REQUIRE(removed.wait_for(3s) == std::future_status::ready);
	CHECK(invoked.get());
	CHECK(removed.get());
	CHECK_FALSE(state->First.HasListeners());
}

TEST_CASE("Handlers fire in subscription order") {
	Event<int> event;

	std::vector<int> order;
	event.Add([&](int) { order.push_back(1); });
	event.Add([&](int) { order.push_back(2); });
	event.Add([&](int) { order.push_back(3); });

	event.Invoke(0);

	REQUIRE(order.size() == 3);
	CHECK(order[0] == 1);
	CHECK(order[1] == 2);
	CHECK(order[2] == 3);
}

TEST_CASE("Calling Add from inside a callback throws to avoid self-deadlock") {
	Event<int> event;

	event.Add([&](int) {
		event.Add([](int) {});
	});

	CHECK_THROWS_AS(event.Invoke(1), std::logic_error);
}

TEST_CASE("Calling Clear from inside a callback throws to avoid self-deadlock") {
	Event<int> event;

	event.Add([&](int) {
		event.Clear();
	});

	CHECK_THROWS_AS(event.Invoke(1), std::logic_error);
}
