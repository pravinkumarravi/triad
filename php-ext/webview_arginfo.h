/* This is a generated file, edit the .stub.php file instead.
 * Stub hash: cecd1fbe22ef4bb80b5bcb6c84af09e20827e76c */

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_WebView___construct, 0, 0, 0)
	ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, title, IS_STRING, 0, "\'\'")
	ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, width, IS_LONG, 0, "1024")
	ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, height, IS_LONG, 0, "768")
	ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, debug, _IS_BOOL, 0, "false")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_setTitle, 0, 1, IS_STATIC, 0)
	ZEND_ARG_TYPE_INFO(0, title, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_getTitle, 0, 0, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_setSize, 0, 2, IS_STATIC, 0)
	ZEND_ARG_TYPE_INFO(0, width, IS_LONG, 0)
	ZEND_ARG_TYPE_INFO(0, height, IS_LONG, 0)
	ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, hint, IS_LONG, 0, "WebView::SIZE_NONE")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_load, 0, 1, IS_STATIC, 0)
	ZEND_ARG_TYPE_INFO(0, asset, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_navigate, 0, 1, IS_STATIC, 0)
	ZEND_ARG_TYPE_INFO(0, url, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_setHtml, 0, 1, IS_STATIC, 0)
	ZEND_ARG_TYPE_INFO(0, html, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_eval, 0, 1, IS_VOID, 0)
	ZEND_ARG_TYPE_INFO(0, js, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_bind, 0, 2, IS_STATIC, 0)
	ZEND_ARG_TYPE_INFO(0, name, IS_STRING, 0)
	ZEND_ARG_TYPE_INFO(0, handler, IS_CALLABLE, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_unbind, 0, 1, IS_VOID, 0)
	ZEND_ARG_TYPE_INFO(0, name, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_onRequest, 0, 1, IS_STATIC, 0)
	ZEND_ARG_TYPE_INFO(0, handler, IS_CALLABLE, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_on, 0, 2, IS_STATIC, 0)
	ZEND_ARG_TYPE_INFO(0, event, IS_STRING, 0)
	ZEND_ARG_TYPE_INFO(0, handler, IS_CALLABLE, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_emit, 0, 1, IS_VOID, 0)
	ZEND_ARG_TYPE_INFO(0, event, IS_STRING, 0)
	ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, data, IS_MIXED, 0, "null")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_run, 0, 0, IS_VOID, 0)
ZEND_END_ARG_INFO()

#define arginfo_class_WebView_close arginfo_class_WebView_run

#define arginfo_class_WebView_platform arginfo_class_WebView_getTitle

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_WebView_supports, 0, 1, _IS_BOOL, 0)
	ZEND_ARG_TYPE_INFO(0, capability, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_METHOD(WebView, __construct);
ZEND_METHOD(WebView, setTitle);
ZEND_METHOD(WebView, getTitle);
ZEND_METHOD(WebView, setSize);
ZEND_METHOD(WebView, load);
ZEND_METHOD(WebView, navigate);
ZEND_METHOD(WebView, setHtml);
ZEND_METHOD(WebView, eval);
ZEND_METHOD(WebView, bind);
ZEND_METHOD(WebView, unbind);
ZEND_METHOD(WebView, onRequest);
ZEND_METHOD(WebView, on);
ZEND_METHOD(WebView, emit);
ZEND_METHOD(WebView, run);
ZEND_METHOD(WebView, close);
ZEND_METHOD(WebView, platform);
ZEND_METHOD(WebView, supports);

static const zend_function_entry class_WebView_methods[] = {
	ZEND_ME(WebView, __construct, arginfo_class_WebView___construct, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, setTitle, arginfo_class_WebView_setTitle, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, getTitle, arginfo_class_WebView_getTitle, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, setSize, arginfo_class_WebView_setSize, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, load, arginfo_class_WebView_load, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, navigate, arginfo_class_WebView_navigate, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, setHtml, arginfo_class_WebView_setHtml, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, eval, arginfo_class_WebView_eval, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, bind, arginfo_class_WebView_bind, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, unbind, arginfo_class_WebView_unbind, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, onRequest, arginfo_class_WebView_onRequest, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, on, arginfo_class_WebView_on, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, emit, arginfo_class_WebView_emit, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, run, arginfo_class_WebView_run, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, close, arginfo_class_WebView_close, ZEND_ACC_PUBLIC)
	ZEND_ME(WebView, platform, arginfo_class_WebView_platform, ZEND_ACC_PUBLIC|ZEND_ACC_STATIC)
	ZEND_ME(WebView, supports, arginfo_class_WebView_supports, ZEND_ACC_PUBLIC|ZEND_ACC_STATIC)
	ZEND_FE_END
};

static zend_class_entry *register_class_WebView(void)
{
	zend_class_entry ce, *class_entry;

	INIT_CLASS_ENTRY(ce, "WebView", class_WebView_methods);
	class_entry = zend_register_internal_class_with_flags(&ce, NULL, ZEND_ACC_FINAL);

	zval const_SIZE_NONE_value;
	ZVAL_LONG(&const_SIZE_NONE_value, 0);
	zend_string *const_SIZE_NONE_name = zend_string_init_interned("SIZE_NONE", sizeof("SIZE_NONE") - 1, 1);
	zend_declare_typed_class_constant(class_entry, const_SIZE_NONE_name, &const_SIZE_NONE_value, ZEND_ACC_PUBLIC, NULL, (zend_type) ZEND_TYPE_INIT_MASK(MAY_BE_LONG));
	zend_string_release(const_SIZE_NONE_name);

	zval const_SIZE_MIN_value;
	ZVAL_LONG(&const_SIZE_MIN_value, 1);
	zend_string *const_SIZE_MIN_name = zend_string_init_interned("SIZE_MIN", sizeof("SIZE_MIN") - 1, 1);
	zend_declare_typed_class_constant(class_entry, const_SIZE_MIN_name, &const_SIZE_MIN_value, ZEND_ACC_PUBLIC, NULL, (zend_type) ZEND_TYPE_INIT_MASK(MAY_BE_LONG));
	zend_string_release(const_SIZE_MIN_name);

	zval const_SIZE_MAX_value;
	ZVAL_LONG(&const_SIZE_MAX_value, 2);
	zend_string *const_SIZE_MAX_name = zend_string_init_interned("SIZE_MAX", sizeof("SIZE_MAX") - 1, 1);
	zend_declare_typed_class_constant(class_entry, const_SIZE_MAX_name, &const_SIZE_MAX_value, ZEND_ACC_PUBLIC, NULL, (zend_type) ZEND_TYPE_INIT_MASK(MAY_BE_LONG));
	zend_string_release(const_SIZE_MAX_name);

	zval const_SIZE_FIXED_value;
	ZVAL_LONG(&const_SIZE_FIXED_value, 3);
	zend_string *const_SIZE_FIXED_name = zend_string_init_interned("SIZE_FIXED", sizeof("SIZE_FIXED") - 1, 1);
	zend_declare_typed_class_constant(class_entry, const_SIZE_FIXED_name, &const_SIZE_FIXED_value, ZEND_ACC_PUBLIC, NULL, (zend_type) ZEND_TYPE_INIT_MASK(MAY_BE_LONG));
	zend_string_release(const_SIZE_FIXED_name);

	return class_entry;
}
