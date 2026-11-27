#ifndef HIGHLIGHT_H_
#define HIGHLIGHT_H_

/*
 * What kind of text a byte of a line is.  The display turns these into
 * terminal colors; the lexer itself knows nothing about terminals.
 */
enum hl_class {
	HL_NORMAL,
	HL_COMMENT,
	HL_STRING,
	HL_PREPROC,
	HL_KEYWORD,
	HL_TYPE,
	HL_NUMBER,
	HL_ESCAPE,
};

/*
 * The languages we have rules for.  Anything else gets the generic
 * rules, which are enough for comments, quotes and numbers.
 */
enum hl_mode {
	HL_MODE_NONE,
	HL_MODE_GENERIC,
	HL_MODE_C,
	HL_MODE_PYTHON,
	HL_MODE_SHELL,
};

/*
 * The only state that has to survive from one line to the next is a
 * block comment that has not been closed yet.
 */
struct highlight {
	int mode;
	int in_comment;
};

int highlight_mode(const char *name);
void highlight_reset(struct highlight *h, int mode);
void highlight_line(char *text, int len, struct highlight *h, unsigned char *classes);
void highlight_scan(char *text, int len, struct highlight *h);

#endif				/* HIGHLIGHT_H_ */
