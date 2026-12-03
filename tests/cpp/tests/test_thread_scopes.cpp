#ifdef TESTS_ENABLED

#include "cpp_test_helpers.h"
#include "sentry/sentry_sdk.h"

#include <godot_cpp/classes/ref.hpp>

#include <thread>

using namespace godot;
using namespace sentry;

namespace sentry {

class ScopesTestAccess {
public:
	static void set_shutting_down(bool p_value) { SentrySDK::ThreadScopes::shutting_down.store(p_value); }
};

} // namespace sentry

namespace {

// Returns the scope's reference count once the thread that created it has exited.
int scope_refs_after_thread_exit(bool p_shutting_down) {
	Ref<SentryScope> scope;
	std::thread worker([&scope, p_shutting_down] {
		scope = SentrySDK::get_singleton()->get_current_scope();
		ScopesTestAccess::set_shutting_down(p_shutting_down);
	});
	worker.join();
	ScopesTestAccess::set_shutting_down(false);
	return scope->get_reference_count();
}

} // namespace

TEST_SUITE("Thread scopes") {
	TEST_CASE("A thread's scope list is destroyed at thread exit while the engine runs") {
		REQUIRED_CHECK(SentrySDK::get_singleton() != nullptr);
		CHECK(scope_refs_after_thread_exit(false) == 1);
	}

	TEST_CASE("A thread's scope list is not destroyed at thread exit once shutdown has started") {
		REQUIRED_CHECK(SentrySDK::get_singleton() != nullptr);
		// The leaked list keeps its reference, so nothing calls into a deinitialised extension.
		CHECK(scope_refs_after_thread_exit(true) == 2);
	}
}

#endif // TESTS_ENABLED
