PACKAGE_STRING = "/src/filemanager"

AM_CPPFLAGS = \
	$(GLIB_CFLAGS) \
	-I$(top_srcdir) \
	-I$(top_srcdir)/lib/vfs \
	-DTEST_SHARE_DIR=\"$(abs_srcdir)/../fixtures\" \
	@CHECK_CFLAGS@

LDADD = \
	$(top_builddir)/src/libinternal.la \
	$(top_builddir)/lib/libmc.la \
	@CHECK_LIBS@

TESTS = \
	cd_expand_wildcards \
	cd_to \
	examine_cd \
	exec_get_export_variables_ext \
	ext__exec_make_shell_string \
	file__move_copy \
	filegui_is_wildcarded \
	get_random_hint \
	has_unquoted_metacharacters \
	update_panels

check_PROGRAMS = $(TESTS)

cd_expand_wildcards_SOURCES = \
	cd_expand_wildcards.c

cd_to_SOURCES = \
	cd_to.c

examine_cd_SOURCES = \
	examine_cd.c

exec_get_export_variables_ext_SOURCES = \
	exec_get_export_variables_ext.c

ext__exec_make_shell_string_SOURCES = \
	ext__exec_make_shell_string.c

file__move_copy_SOURCES = \
	file__move_copy.c

get_random_hint_SOURCES = \
	get_random_hint.c

filegui_is_wildcarded_SOURCES = \
	filegui_is_wildcarded.c

has_unquoted_metacharacters_SOURCES = \
	has_unquoted_metacharacters.c

update_panels_SOURCES = \
	update_panels.c
