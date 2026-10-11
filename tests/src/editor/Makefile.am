PACKAGE_STRING = "/src/editor"

AM_CPPFLAGS = \
	-DTEST_SHARE_DIR=\"$(abs_srcdir)/../fixtures\" \
	$(GLIB_CFLAGS) \
	-I$(top_srcdir) \
	@CHECK_CFLAGS@

LDADD = \
	$(top_builddir)/src/libinternal.la \
	$(top_builddir)/lib/libmc.la \
	@CHECK_LIBS@

EXTRA_DIST = edit_complete_word_cmd_test_data.txt.in

TESTS = \
	edit_complete_word_cmd \
	edit_insert_column_of_text \
	edit_marks \
	edit_replace_cmd \
	edit_undo_redo \
	edit_write_stream \
	format_paragraph

check_PROGRAMS = $(TESTS)

edit_complete_word_cmd_SOURCES = \
	edit_complete_word_cmd.c

edit_insert_column_of_text_SOURCES = \
	edit_insert_column_of_text.c

edit_marks_SOURCES = \
	edit_marks.c

edit_replace_cmd_SOURCES = \
	edit_replace_cmd.c

edit_undo_redo_SOURCES = \
	edit_undo_redo.c

edit_write_stream_SOURCES = \
	edit_write_stream.c

format_paragraph_SOURCES = \
	format_paragraph.c
