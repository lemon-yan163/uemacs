/*	tcap.c
 *
 *	Unix V7 SysV and BS4 Termcap video driver
 *
 *	modified by Petri Kutvonen
 */

/*
 * Defining this to 1 breaks tcapopen() - it doesn't check if the
 * sceen size has changed.
 *	-lbt
 */
#define	termdef	1				/* Don't define "term" external. */

#include <curses.h>
#include <stdio.h>
#include <term.h>

#include "estruct.h"
#include "globals.h"
#include "efunc.h"

#include <signal.h>

#define	MARGIN	8
#define	SCRSIZ	64
#define	NPAUSE	0				/* Pause in 0.1 seconds */
#define BEL     0x07
#define ESC     0x1B

void tcapkopen(void);
void tcapkclose(void);
void tcapmove(int, int);
void tcapeeol(void);
void tcapeeop(void);
void tcapbeep(void);
void tcaprev(int);
static void putpad(char *str);

void tcapopen(void);
void tcapclose(void);

#define TCAPSLEN 1024
static char tcapbuf[TCAPSLEN];
static char *UP, PC, *CM, *CE, *CL, *SO, *SE;
static char *AF, *OP;
static char *VI, *VE;
static int colors;

static char *TI, *TE;

struct terminal term = {
	0,					/* These four values are set dynamically at open time. */
	0,
	0,
	0,
	MARGIN,
	SCRSIZ,
	NPAUSE,
};

void tcapopen(void)
{
	char *t, *p;
	char tcbuf[1024];
	char *tv_stype;
	char err_str[72];
	int int_col, int_row;

	if ((tv_stype = getenv("TERM")) == NULL) {
		puts("Environment variable TERM not defined!");
		exit(1);
	}

	if ((tgetent(tcbuf, tv_stype)) != 1) {
		sprintf(err_str, "Unknown terminal type %s!", tv_stype);
		puts(err_str);
		exit(1);
	}

	/* Get screen size from system, or else from termcap.  */
	getscreensize(&int_col, &int_row);
	term.t_nrow = int_row - 1;
	term.t_ncol = int_col;

	if ((term.t_nrow <= 0)
	    && (term.t_nrow = (short)tgetnum("li") - 1) == -1) {
		puts("termcap entry incomplete (lines)");
		exit(1);
	}

	if ((term.t_ncol <= 0)
	    && (term.t_ncol = (short)tgetnum("co")) == -1) {
		puts("Termcap entry incomplete (columns)");
		exit(1);
	}
	term.t_mrow = MAXROW;
	term.t_mcol = MAXCOL;
	if (term.t_nrow > MAXROW - 1)
		term.t_nrow = MAXROW - 1;
	if (term.t_ncol > MAXCOL)
		term.t_ncol = MAXCOL;
	p = tcapbuf;
	t = tgetstr("pc", &p);
	if (t)
		PC = *t;
	else
		PC = 0;

	CL = tgetstr("cl", &p);
	CM = tgetstr("cm", &p);
	CE = tgetstr("ce", &p);
	UP = tgetstr("up", &p);
	SE = tgetstr("se", &p);
	SO = tgetstr("so", &p);
	if (SO != NULL)
		can_reverse_video = TRUE;

	AF = tgetstr("AF", &p);			/* set foreground color */
	OP = tgetstr("op", &p);			/* and back to the default */
	colors = tgetnum("Co");

	if (tgetnum("sg") > 0) {		/* can reverse be used? P.K. */
		can_reverse_video = FALSE;
		SE = NULL;
		SO = NULL;
	}
	TI = tgetstr("ti", &p);			/* terminal init and exit */
	TE = tgetstr("te", &p);
	VI = tgetstr("vi", &p);			/* cursor invisible */
	VE = tgetstr("ve", &p);			/* and normal again */

	if (CL == NULL || CM == NULL || UP == NULL) {
		puts("Incomplete termcap entry\n");
		exit(1);
	}

	if (CE == NULL)				/* will we be able to use clear to EOL? */
		can_erase_to_eol = FALSE;

	if (p >= &tcapbuf[TCAPSLEN]) {
		puts("Terminal description too big!\n");
		exit(1);
	}
	ttopen();
}

void tcapclose(void)
{
	tcapcolor(0);
	putpad(tgoto(CM, 0, term.t_nrow));
	putpad(TE);
	ttflush();
	ttclose();
}

void tcapkopen(void)
{
	putpad(TI);
	ttflush();
	shown_row = 999;
	shown_col = 999;
	screen_garbage = TRUE;
}

void tcapkclose(void)
{
	putpad(TE);
	ttflush();
}

void tcapmove(int row, int col)
{
	putpad(tgoto(CM, col, row));
}

void tcapeeol(void)
{
	putpad(CE);
}

void tcapeeop(void)
{
	putpad(CL);
}

/*
 * Change reverse video status
 *
 * @state: FALSE = normal video, TRUE = reverse video.
 */
void tcaprev(int state)
{
	if (state) {
		if (SO != NULL)
			putpad(SO);
	} else if (SE != NULL)
		putpad(SE);
}

/*
 * Change the foreground color.  Zero means what the terminal considers
 * normal; anything else is one of its color numbers.  Terminals without
 * colors, or without the capability strings, simply do nothing.
 */
void tcapcolor(int color)
{
	if (!AF || colors <= 0)
		return;

	if (color <= 0) {
		if (OP)
			putpad(OP);
		return;
	}

	/*
	 * Some of the Vim colors are 256-color palette entries.  On a
	 * terminal without that many colors, fall back to the nearest
	 * bright ANSI color.
	 */
	if (colors < 256) {
		switch (color) {
		case 81:			/* PreProc: light blue */
			color = 14;
			break;
		case 121:			/* Type: light green */
			color = 10;
			break;
		case 224:			/* Special: light pink */
			color = 13;
			break;
		}
	}

	/* A terminal with only eight colors has no bright variants. */
	if (color >= 8 && colors <= 8)
		color -= 8;
	if (color >= colors)
		color = colors - 1;
	putpad(tparm(AF, color));
}

/*
 * Hide or show the hardware cursor.  A full repaint walks the cursor
 * down the screen and back again; without this, that trip is visible.
 */
void tcapcursor(int show)
{
	if (!VI || !VE)
		return;
	if (show)
		putpad(VE);
	else
		putpad(VI);
}

void tcapbeep(void)
{
	ttputc(BEL);
}

static void putpad(char *str)
{
	tputs(str, 1, ttputc);
}
