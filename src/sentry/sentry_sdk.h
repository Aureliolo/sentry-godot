#pragma once

#include "sentry/integrations/sentry_integration.h"
#include "sentry/internal_sdk.h"
#include "sentry/level.h"
#include "sentry/runtime_config.h"
#include "sentry/sentry_attachment.h"
#include "sentry/sentry_bad_code.h"
#include "sentry/sentry_breadcrumb.h"
#include "sentry/sentry_event.h"
#include "sentry/sentry_logger.h"
#include "sentry/sentry_metrics.h"
#include "sentry/sentry_options.h"
#include "sentry/sentry_scope.h"
#include "sentry/sentry_span.h"

#include <godot_cpp/classes/mutex.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/templates/local_vector.hpp>
#include <godot_cpp/templates/safe_refcount.hpp>
#include <atomic>
#include <memory>

using namespace godot;

namespace sentry {

// Entry point for Sentry SDK users.
// This singleton class exposes the public API of the Sentry SDK for the Godot Engine.
class SentrySDK : public Object {
	GDCLASS(SentrySDK, Object);

public:
	// SentrySDK.Level is actually defined in sentry/level.h.
	// In Godot API, extensions can't expose global enums - it must belong to a class.
	// This structure is needed to avoid circular dependencies between this and other headers that use Level enum.
	using Level = sentry::Level;

	// sentry-native's values, so they pass through unchanged.
	enum UserConsent {
		USER_CONSENT_UNKNOWN = -1,
		USER_CONSENT_REVOKED = 0,
		USER_CONSENT_GIVEN = 1,
	};

	struct TraceContext {
		String trace_id;
		String parent_span_id;
	};

private:
#ifdef TESTS_ENABLED
	friend class IntegrationTestAccess;
	friend class ScopesTestAccess;
#endif

	static SentrySDK *singleton;

	// Scopes are thread-local. _fork_scope() scopes are removed by _pop_scope(),
	// but each thread's lazily-created root scope lives until the thread exits or
	// the SDK is reinitialized/closed. init() and close() bump a global epoch so
	// threads can detect and discard stale scope stacks on next access.
	//
	// A worker thread's list is destroyed by the C runtime at process exit, after the extension
	// is gone, and unreferencing a SentryScope then crashes. Once shutdown starts, a thread's
	// list is leaked instead of destroyed.
	struct ThreadScopes {
		static std::atomic<bool> shutting_down;
		List<Ref<SentryScope>> *list = nullptr;

		List<Ref<SentryScope>> *operator->() {
			if (!list) {
				list = memnew(List<Ref<SentryScope>>);
			}
			return list;
		}
		~ThreadScopes() {
			if (list && !shutting_down.load()) {
				memdelete(list);
			}
		}
	};
	static thread_local ThreadScopes current_scopes;
	static SafeNumeric<uint32_t> scopes_epoch;
	static thread_local uint32_t local_scopes_epoch;

	Ref<SentryOptions> options;
	std::unique_ptr<sentry::InternalSDK> internal_sdk;
	Ref<RuntimeConfig> runtime_config;
	LocalVector<SentryIntegration *> _integrations;
	bool is_auto_initializing = false;
	bool is_configuring = false;

	TraceContext trace_context;

	// Public API objects exposed as nested SentrySDK properties.
	SentryLogger *logger = nullptr;
	SentryMetrics *metrics = nullptr;
	SentryBadCode *bad_code = nullptr;

	void _init_contexts();
	void _init_user();
	Vector<Ref<SentryAttachment>> _get_default_attachments();
	void _auto_initialize();
	void _on_engine_shutdown();

	void _init_integrations(const Ref<SentryOptions> &p_options);
	// Takes ownership of p_integration, including when setup fails.
	void _add_integration(SentryIntegration *p_integration, const Ref<SentryOptions> &p_options);
	void _teardown_integrations();

	// Marks every thread's scope stack as stale.
	void _invalidate_scopes();

	// Clones the source scope and makes it the current scope on the calling thread.
	Ref<SentryScope> _fork_scope(const Ref<SentryScope> &p_source);

	// Removes the scope from the current thread's scope stack.
	_FORCE_INLINE_ void _pop_scope(const Ref<SentryScope> &p_scope) { current_scopes->erase(p_scope); }

protected:
	static void _bind_methods();

	void _notification(int p_what);

public:
	static void create_singleton();
	static void destroy_singleton();
	static SentrySDK *get_singleton() { return singleton; }

	_FORCE_INLINE_ Ref<SentryOptions> get_options() const { return options; }
	_FORCE_INLINE_ sentry::InternalSDK *get_internal_sdk() const { return internal_sdk.get(); }
	_FORCE_INLINE_ Ref<RuntimeConfig> get_runtime_config() const { return runtime_config; }

	// * Exported API

	void init(const Callable &p_configuration_callback = Callable());
	void close();
	bool is_enabled() const { return internal_sdk->is_enabled(); }

	void add_breadcrumb(const Ref<SentryBreadcrumb> &p_breadcrumb);

	void set_context(const String &p_key, const Dictionary &p_value);

	void set_tag(const String &p_key, const String &p_value);
	void set_tags(const Dictionary &p_tags);
	void remove_tag(const String &p_key);

	void set_user(const Ref<SentryUser> &p_user);
	void remove_user();

	void start_new_trace();
	void set_trace(const String &p_trace_id, const String &p_parent_span_id);

	// * Consent, held to when SentryOptions.require_user_consent is on.

	void give_user_consent() { internal_sdk->set_user_consent(USER_CONSENT_GIVEN); }
	void revoke_user_consent() { internal_sdk->set_user_consent(USER_CONSENT_REVOKED); }
	void reset_user_consent() { internal_sdk->set_user_consent(USER_CONSENT_UNKNOWN); }
	UserConsent get_user_consent() const { return (UserConsent)internal_sdk->get_user_consent(); }
	Array get_pending_crash_reports() const { return internal_sdk->get_pending_crash_reports(); }
	int discard_pending_crash_reports() { return internal_sdk->discard_pending_crash_reports(); }
	bool discard_pending_crash_report(const String &p_id) { return internal_sdk->discard_pending_crash_report(p_id); }
	String dump_without_crash(const Dictionary &p_tags = Dictionary()) { return internal_sdk->dump_without_crash(p_tags); }

	_FORCE_INLINE_ SentryLogger *get_logger() const { return logger; }
	_FORCE_INLINE_ SentryMetrics *get_metrics() const { return metrics; }
	_FORCE_INLINE_ SentryBadCode *get_bad_code() const { return bad_code; }

	String capture_message(const String &p_message, sentry::Level p_level = sentry::LEVEL_INFO);
	String get_last_event_id() const;

	Ref<SentryEvent> create_event() const;
	String capture_event(const Ref<SentryEvent> &p_event);

	void capture_feedback(const Ref<SentryFeedback> &p_feedback);

	void add_attachment(const Ref<SentryAttachment> &p_attachment);
	void clear_attachments();

	void set_attribute(const String &p_name, const Variant &p_value);
	void remove_attribute(const String &p_name);

	// * Scopes

	Ref<SentryScope> get_current_scope() const;
	Variant with_scope(const Callable &p_callable);

	// * Spans

	// p_parent_span is INHERIT_ACTIVE_SPAN, null for a new root span, or the parent SentrySpan.
	// Its default is no Object: Godot 4.8 keeps a bound method's default values until after ObjectDB is
	// torn down, so an Object default is destroyed against a freed ObjectDB and crashes every exit.
	static constexpr bool INHERIT_ACTIVE_SPAN = false;
	Ref<SentrySpan> start_span(const String &p_name, const Dictionary &p_attributes = {},
			const Variant &p_parent_span = INHERIT_ACTIVE_SPAN, bool p_active = true);
	Variant with_span(const String &p_name, const Callable &p_callable);
	Ref<SentrySpan> get_active_span() const;

	// * Hidden API methods -- used in testing

	void set_before_send(const Callable &p_callable) { options->set_before_send(p_callable); }
	void unset_before_send() { options->set_before_send(Callable()); }
	Callable get_before_send() { return options->get_before_send(); }

	// * Not exposed in the public API

	void prepare_and_auto_initialize();

	_FORCE_INLINE_ TraceContext get_trace_context() const { return trace_context; }

	void notify_span_ended(const SentrySpan *p_span);

	SentrySDK();
	~SentrySDK();
};

#define SENTRY_OPTIONS() (sentry::SentrySDK::get_singleton()->get_options())
#define INTERNAL_SDK() (sentry::SentrySDK::get_singleton()->get_internal_sdk())

} // namespace sentry

VARIANT_ENUM_CAST(sentry::SentrySDK::Level);
VARIANT_ENUM_CAST(sentry::SentrySDK::UserConsent);
