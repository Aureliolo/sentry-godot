#ifdef TESTS_ENABLED

#include "cpp_test_helpers.h"
#include "sentry/logging/print.h"
#include "sentry/sentry_options.h"

using namespace godot;

TEST_CASE("Logging with no options never dereferences them and prints errors only") {
	const Ref<sentry::SentryOptions> none;
	CHECK_FALSE(sentry::logging::should_print(sentry::LEVEL_DEBUG, none));
	CHECK_FALSE(sentry::logging::should_print(sentry::LEVEL_WARNING, none));
	CHECK(sentry::logging::should_print(sentry::LEVEL_ERROR, none));
	CHECK(sentry::logging::should_print(sentry::LEVEL_FATAL, none));
}

#endif // TESTS_ENABLED
