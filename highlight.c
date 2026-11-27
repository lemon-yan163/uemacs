/*
 *	highlight.c
 *
 *	Syntax coloring.  The lexer in this file only says what kind of
 *	text each byte of a line is; display.c decides what color that
 *	turns into.
 *
 *	The only state carried between lines is an open block comment,
 *	so a comment that spans lines stays a comment all the way down.
 *
 *	The rules are deliberately small.  This is not a C parser, and it
 *	is not trying to be one: it has to be fast enough to run while
 *	somebody is typing, and wrong colors are cheaper than wrong text.
 */

#include <ctype.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>

#include "estruct.h"
#include "globals.h"
#include "highlight.h"
#include "util.h"

static const char *const c_statements[] = {
	"asm", "break", "case", "continue", "default", "do", "else",
	"for", "goto", "if", "return", "sizeof", "switch", "while",
	"catch", "delete", "new", "operator", "static_cast", "dynamic_cast",
	"reinterpret_cast", "const_cast", "this", "throw", "try",
};

static const char *const c_types[] = {
	"auto", "bool", "char", "const", "constexpr", "consteval",
	"constinit", "decltype", "double", "enum", "explicit", "extern",
	"final", "float", "friend", "inline", "int", "long", "mutable",
	"namespace", "noexcept", "override", "private", "protected",
	"public", "register", "restrict", "short", "signed", "static",
	"struct", "template", "typedef", "typename", "union", "unsigned",
	"using", "virtual", "void", "volatile", "_Atomic", "_Bool",
	"_Complex", "_Imaginary", "_Thread_local",
	"size_t", "ssize_t", "ptrdiff_t", "intptr_t", "uintptr_t",
	"int8_t", "int16_t", "int32_t", "int64_t",
	"uint8_t", "uint16_t", "uint32_t", "uint64_t", "FILE",
};

static const char *const c_constants[] = {
	"false", "nullptr", "true", "NULL", "EOF",
};

static const char *const c_directives[] = {
	"assert", "define", "elif", "elifdef", "elifndef", "else", "embed",
	"endif", "endregion", "error", "ident", "if", "ifdef", "ifndef",
	"import", "include", "include_next", "line", "pragma", "region",
	"sccs", "unassert", "undef", "using", "warning",
};

static const char *const python_keywords[] = {
	"and", "as", "assert", "async", "await", "break", "class",
	"continue", "def", "del", "elif", "else", "except", "finally",
	"for", "from", "global", "if", "import", "in", "is", "lambda",
	"nonlocal", "not", "or", "pass", "raise", "return", "try",
	"while", "with", "yield", "True", "False", "None",
};

static const char *const shell_keywords[] = {
	"if", "then", "else", "elif", "fi", "for", "while", "until",
	"do", "done", "case", "esac", "function", "in", "select", "time",
	"export", "local", "readonly", "unset",
};

/*
 * The file name decides which set of rules to use.  A buffer without a
 * name, or with a suffix we do not know, still gets the generic rules.
 */
int highlight_mode(const char *name)
{
	const char *base;
	const char *dot;

	if (!name || !*name)
		return HL_MODE_GENERIC;

	base = strrchr(name, '/');
	base = base ? base + 1 : name;
	dot = strrchr(base, '.');

	if (dot) {
		if (!strcasecmp(dot, ".c") || !strcasecmp(dot, ".h") ||
		    !strcasecmp(dot, ".cc") || !strcasecmp(dot, ".cpp") ||
		    !strcasecmp(dot, ".cxx") || !strcasecmp(dot, ".hpp") ||
		    !strcasecmp(dot, ".hh") || !strcasecmp(dot, ".hxx"))
			return HL_MODE_C;
		if (!strcasecmp(dot, ".py") || !strcasecmp(dot, ".pyw"))
			return HL_MODE_PYTHON;
		if (!strcasecmp(dot, ".sh") || !strcasecmp(dot, ".bash") ||
		    !strcasecmp(dot, ".zsh") || !strcasecmp(dot, ".ksh"))
			return HL_MODE_SHELL;
	}

	return HL_MODE_GENERIC;
}

void highlight_reset(struct highlight *h, int mode)
{
	h->mode = mode;
	h->in_comment = 0;
}

static void mark(unsigned char *classes, int from, int to, int class)
{
	if (!classes)
		return;
	while (from < to)
		classes[from++] = class;
}

static bool word_in(const char *word, int len, const char *const *table, int nr)
{
	for (int i = 0; i < nr; i++) {
		const char *entry = table[i];

		if ((int)strlen(entry) == len && !memcmp(entry, word, len))
			return true;
	}
	return false;
}

static bool ident_start(unsigned char c)
{
	return c == '_' || isalpha(c) || c >= 0x80;
}

static bool ident_char(unsigned char c)
{
	return c == '_' || isalnum(c) || c >= 0x80;
}

/*
 * A block comment, starting at the slash of the opening delimiter and
 * ending after the closing one.  If the line ends first, the state says
 * the next line is still inside it.
 */
static int scan_block(char *text, int len, int i, struct highlight *h,
		      unsigned char *classes)
{
	int start = i;

	while (i < len) {
		if (text[i] == '*' && i + 1 < len && text[i + 1] == '/') {
			i += 2;
			h->in_comment = 0;
			mark(classes, start, i, HL_COMMENT);
			return i;
		}
		i++;
	}
	h->in_comment = 1;
	mark(classes, start, len, HL_COMMENT);
	return len;
}

static bool hex_digit(unsigned char c)
{
	return (c >= '0' && c <= '9') ||
	       (c >= 'a' && c <= 'f') ||
	       (c >= 'A' && c <= 'F');
}

/*
 * Mark the backslash escapes inside a quoted string.  Vim gives them
 * their own color, separate from the rest of the string.
 */
static void mark_escapes(char *text, int from, int to, unsigned char *classes)
{
	int i = from;

	while (i < to) {
		int j, n;

		if (text[i] != '\\') {
			i++;
			continue;
		}

		j = i + 1;
		if (j >= to) {
			mark(classes, i, to, HL_ESCAPE);
			break;
		}

		switch (text[j]) {
		case 'x':
		case 'X':
			j++;
			while (j < to && hex_digit((unsigned char)text[j]))
				j++;
			break;
		case 'u':
			j++;
			for (n = 0; n < 4 && j < to &&
			     hex_digit((unsigned char)text[j]); n++)
				j++;
			break;
		case 'U':
			j++;
			for (n = 0; n < 8 && j < to &&
			     hex_digit((unsigned char)text[j]); n++)
				j++;
			break;
		default:
			j++;
			if (text[i + 1] >= '0' && text[i + 1] <= '7') {
				for (n = 1; n < 3 && j < to &&
				     text[j] >= '0' && text[j] <= '7'; n++)
					j++;
			}
			break;
		}

		mark(classes, i, j, HL_ESCAPE);
		i = j;
	}
}

static int scan_string(char *text, int len, int i, unsigned char *classes)
{
	int start = i;
	char quote = text[i];

	i++;
	while (i < len) {
		if (text[i] == '\\' && i + 1 < len) {
			i += 2;
			continue;
		}
		if (text[i] == quote) {
			i++;
			break;
		}
		i++;
	}
	mark(classes, start, i, HL_STRING);
	mark_escapes(text, start, i, classes);
	return i;
}

static int scan_number(char *text, int len, int i, unsigned char *classes)
{
	int start = i;

	while (i < len) {
		unsigned char c = text[i];

		if (isalnum(c) || c == '_' || c == '.')
			i++;
		else if ((c == '+' || c == '-') && i > start &&
			 (text[i - 1] == 'e' || text[i - 1] == 'E' ||
			  text[i - 1] == 'p' || text[i - 1] == 'P'))
			i++;
		else
			break;
	}
	mark(classes, start, i, HL_NUMBER);
	return i;
}

static int scan_ident(char *text, int len, int i, int mode,
		      unsigned char *classes)
{
	int start = i;
	int class = HL_NORMAL;

	while (i < len && ident_char((unsigned char)text[i]))
		i++;

	if (mode == HL_MODE_C) {
		if (word_in(text + start, i - start, c_constants,
			    ARRAY_SIZE(c_constants)))
			class = HL_NUMBER;
		else if (word_in(text + start, i - start, c_statements,
				 ARRAY_SIZE(c_statements)))
			class = HL_KEYWORD;
		else if (word_in(text + start, i - start, c_types,
				 ARRAY_SIZE(c_types)))
			class = HL_TYPE;
	} else if (mode == HL_MODE_PYTHON) {
		if (word_in(text + start, i - start, python_keywords,
			    ARRAY_SIZE(python_keywords)))
			class = HL_KEYWORD;
	} else if (mode == HL_MODE_SHELL) {
		if (word_in(text + start, i - start, shell_keywords,
			    ARRAY_SIZE(shell_keywords)))
			class = HL_KEYWORD;
	}

	mark(classes, start, i, class);
	return i;
}

/*
 * Classify one line.  'classes' is one byte per input byte, or NULL
 * when the caller only wants the rest of the lexer state.
 */
void highlight_line(char *text, int len, struct highlight *h,
		    unsigned char *classes)
{
	int i = 0;
	bool bol = true;

	if (classes)
		memset(classes, HL_NORMAL, len);

	if (h->in_comment) {
		i = scan_block(text, len, 0, h, classes);
		bol = false;
	}

	while (i < len) {
		unsigned char c = text[i];

		if (c == ' ' || c == '\t') {
			i++;
			continue;
		}

		if (c == '#' && (h->mode != HL_MODE_C || bol)) {
			if (h->mode != HL_MODE_C) {
				mark(classes, i, len, HL_COMMENT);
				break;
			}

			/*
			 * Color the '#' and the directive name, then let
			 * the rest of the line go through the normal
			 * rules.  Marking the whole line as preprocessor
			 * used to hide an opening comment, which then
			 * colored the following lines wrong.
			 */
			{
				int j = i + 1;
				int ds;

				while (j < len && (text[j] == ' ' || text[j] == '\t'))
					j++;
				ds = j;
				while (j < len && ident_char((unsigned char)text[j]))
					j++;

				/*
				 * Only a complete, known directive is
				 * preprocessor.  '#' alone, or a half
				 * typed "#defin", stays ordinary text
				 * until the word is finished.
				 */
				if (!word_in(text + ds, j - ds, c_directives,
					     ARRAY_SIZE(c_directives))) {
					i = j;
					bol = false;
					continue;
				}

				mark(classes, i, j, HL_PREPROC);

				if ((j - ds == 7 && !memcmp(text + ds, "include", 7)) ||
				    (j - ds == 12 && !memcmp(text + ds, "include_next", 12)) ||
				    (j - ds == 6 && !memcmp(text + ds, "import", 6))) {
					int k = j;

					while (k < len && (text[k] == ' ' || text[k] == '\t'))
						k++;
					if (k < len && text[k] == '<') {
						int e = k + 1;

						while (e < len && text[e] != '>')
							e++;
						if (e < len)
							e++;
						mark(classes, k, e, HL_STRING);
						j = e;
					}
				}
				i = j;
				bol = false;
				continue;
			}
		}

		if (c == '/' && i + 1 < len && text[i + 1] == '/') {
			mark(classes, i, len, HL_COMMENT);
			break;
		}

		if (c == '/' && i + 1 < len && text[i + 1] == '*') {
			h->in_comment = 1;
			i = scan_block(text, len, i, h, classes);
			bol = false;
			continue;
		}

		if (c == '\'' && i > 0 &&
		    ident_char((unsigned char)text[i - 1])) {
			/* an apostrophe in a word, not a quote */
			i++;
			bol = false;
			continue;
		}

		if (c == '"' || c == '\'' ||
		    (h->mode == HL_MODE_SHELL && c == '`')) {
			i = scan_string(text, len, i, classes);
			bol = false;
			continue;
		}

		if (isdigit(c)) {
			i = scan_number(text, len, i, classes);
			bol = false;
			continue;
		}

		if (ident_start(c)) {
			i = scan_ident(text, len, i, h->mode, classes);
			bol = false;
			continue;
		}

		i++;
		bol = false;
	}
}

void highlight_scan(char *text, int len, struct highlight *h)
{
	highlight_line(text, len, h, NULL);
}
