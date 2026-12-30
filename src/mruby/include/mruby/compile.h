/**
** @file mruby/compile.h - mruby parser
**
** See Copyright Notice in mruby.h
*/

#ifndef MRUBY_COMPILE_H
#define MRUBY_COMPILE_H

#include "common.h"
#include "mruby/mempool.h"

/**
 * mruby Compiler
 */
MRB_BEGIN_DECL

#include <mruby.h>

struct mrb_parser_state;
/* load context */
typedef struct mrb_ccontext
{
    mrb_sym *syms;
    int slen;
    char *filename;
    uint16_t lineno;
    int (*partial_hook)(struct mrb_parser_state *);
    void *partial_data;
    struct RClass *target_class;
    mrb_bool capture_errors : 1;
    mrb_bool no_exec : 1;
    mrb_bool keep_lv : 1;
    mrb_bool no_optimize : 1;
    mrb_bool no_ext_ops : 1;
    struct RProc *upper;

    size_t parser_nerr;
} mrb_ccontext; /* compiler context */

MRB_API mrb_ccontext *mrb_ccontext_new(mrb_state *mrb);
MRB_API void mrb_ccontext_free(mrb_state *mrb, mrb_ccontext *cxt);
MRB_API const char *mrb_ccontext_filename(mrb_state *mrb, mrb_ccontext *c, const char *s);
MRB_API void mrb_ccontext_partial_hook(mrb_state *mrb, mrb_ccontext *c,
                                       int (*partial_hook)(struct mrb_parser_state *), void *data);
MRB_API void mrb_ccontext_cleanup_local_variables(mrb_state *mrb, mrb_ccontext *c);

/* compatibility macros */
#define mrbc_context mrb_ccontext
#define mrbc_context_new mrb_ccontext_new
#define mrbc_context_free mrb_ccontext_free
#define mrbc_filename mrb_ccontext_filename
#define mrbc_partial_hook mrb_ccontext_partial_hook
#define mrbc_cleanup_local_variables mrb_ccontext_cleanup_local_variables

/* AST node structure */
typedef struct mrb_ast_node
{
    struct mrb_ast_node *car, *cdr;
    uint16_t lineno, filename_index;
} mrb_ast_node;

/* lexer states */
enum mrb_lex_state_enum
{
    EXPR_BEG,    /* ignore newline, +/- is a sign. */
    EXPR_END,    /* newline significant, +/- is an operator. */
    EXPR_ENDARG, /* ditto, and unbound braces. */
    EXPR_ENDFN,  /* ditto, and unbound braces. */
    EXPR_ARG,    /* newline significant, +/- is an operator. */
    EXPR_CMDARG, /* newline significant, +/- is an operator. */
    EXPR_MID,    /* newline significant, +/- is a sign. */
    EXPR_FNAME,  /* ignore newline, no reserved words. */
    EXPR_DOT,    /* right after '.' or '::', no reserved words. */
    EXPR_CLASS,  /* immediate after 'class', no here document. */
    EXPR_VALUE,  /* alike EXPR_BEG but label is disallowed. */
    EXPR_MAX_STATE
};

/* saved error message */
struct mrb_parser_message
{
    uint16_t lineno;
    int column;
    char *message;
};

#define STR_FUNC_PARSING 0x01
#define STR_FUNC_EXPAND 0x02
#define STR_FUNC_REGEXP 0x04
#define STR_FUNC_WORD 0x08
#define STR_FUNC_SYMBOL 0x10
#define STR_FUNC_ARRAY 0x20
#define STR_FUNC_HEREDOC 0x40
#define STR_FUNC_XQUOTE 0x80

enum mrb_string_type
{
    str_not_parsing = (0),
    str_squote = (STR_FUNC_PARSING),
    str_dquote = (STR_FUNC_PARSING | STR_FUNC_EXPAND),
    str_regexp = (STR_FUNC_PARSING | STR_FUNC_REGEXP | STR_FUNC_EXPAND),
    str_sword = (STR_FUNC_PARSING | STR_FUNC_WORD | STR_FUNC_ARRAY),
    str_dword = (STR_FUNC_PARSING | STR_FUNC_WORD | STR_FUNC_ARRAY | STR_FUNC_EXPAND),
    str_ssym = (STR_FUNC_PARSING | STR_FUNC_SYMBOL),
    str_ssymbols = (STR_FUNC_PARSING | STR_FUNC_SYMBOL | STR_FUNC_ARRAY),
    str_dsymbols = (STR_FUNC_PARSING | STR_FUNC_SYMBOL | STR_FUNC_ARRAY | STR_FUNC_EXPAND),
    str_heredoc = (STR_FUNC_PARSING | STR_FUNC_HEREDOC),
    str_xquote = (STR_FUNC_PARSING | STR_FUNC_XQUOTE | STR_FUNC_EXPAND),
};

/* heredoc structure */
struct mrb_parser_heredoc_info
{
    mrb_bool allow_indent : 1;
    mrb_bool remove_indent : 1;
    mrb_bool line_head : 1;
    size_t indent;
    mrb_ast_node *indented;
    enum mrb_string_type type;
    const char *term;
    int term_len;
    mrb_ast_node *doc;
};

#define MRB_PARSER_TOKBUF_MAX (UINT16_MAX - 1)
#define MRB_PARSER_TOKBUF_SIZE 256

/*
 * The tokens the lexer hands the grammar, for a tool that keeps a source's
 * layout, such as the engine's Ruby formatter (badger/ruby_format.h). A token
 * of one character, such as '+' or '(', is that character; every other token
 * is one of these, numbered from 256. The grammar's own numbers are private to
 * the parser, which translates them.
 */
enum mrb_token_kind
{
    MRB_TOKEN_OTHER = 256, /* a token of the grammar that no tool asks about */
    MRB_TOKEN_CLASS,
    MRB_TOKEN_MODULE,
    MRB_TOKEN_DEF,
    MRB_TOKEN_BEGIN,
    MRB_TOKEN_IF,
    MRB_TOKEN_UNLESS,
    MRB_TOKEN_WHILE,
    MRB_TOKEN_UNTIL,
    MRB_TOKEN_FOR,
    MRB_TOKEN_UNDEF,
    MRB_TOKEN_RESCUE,
    MRB_TOKEN_ENSURE,
    MRB_TOKEN_END,
    MRB_TOKEN_THEN,
    MRB_TOKEN_ELSIF,
    MRB_TOKEN_ELSE,
    MRB_TOKEN_CASE,
    MRB_TOKEN_WHEN,
    MRB_TOKEN_BREAK,
    MRB_TOKEN_NEXT,
    MRB_TOKEN_REDO,
    MRB_TOKEN_RETRY,
    MRB_TOKEN_IN,
    MRB_TOKEN_DO,        /* do of a block of a call with parentheses or a receiver */
    MRB_TOKEN_DO_COND,   /* do of while, until or for */
    MRB_TOKEN_DO_BLOCK,  /* do of a block of a command: a call without parentheses */
    MRB_TOKEN_DO_LAMBDA, /* do of -> */
    MRB_TOKEN_RETURN,
    MRB_TOKEN_YIELD,
    MRB_TOKEN_SUPER,
    MRB_TOKEN_SELF,
    MRB_TOKEN_NIL,
    MRB_TOKEN_TRUE,
    MRB_TOKEN_FALSE,
    MRB_TOKEN_AND,
    MRB_TOKEN_OR,
    MRB_TOKEN_NOT,
    MRB_TOKEN_MODIFIER_IF,
    MRB_TOKEN_MODIFIER_UNLESS,
    MRB_TOKEN_MODIFIER_WHILE,
    MRB_TOKEN_MODIFIER_UNTIL,
    MRB_TOKEN_MODIFIER_RESCUE,
    MRB_TOKEN_ALIAS,
    MRB_TOKEN_BEGIN_BLOCK, /* BEGIN */
    MRB_TOKEN_END_BLOCK,   /* END */
    MRB_TOKEN_LINE,        /* __LINE__ */
    MRB_TOKEN_FILE,        /* __FILE__ */
    MRB_TOKEN_ENCODING,    /* __ENCODING__ */
    MRB_TOKEN_IDENTIFIER,
    MRB_TOKEN_FID, /* a name that ends in ! or ? */
    MRB_TOKEN_GVAR,
    MRB_TOKEN_IVAR,
    MRB_TOKEN_CONSTANT,
    MRB_TOKEN_CVAR,
    MRB_TOKEN_LABEL_TAG, /* the : of a label, name: */
    MRB_TOKEN_INTEGER,
    MRB_TOKEN_FLOAT,
    MRB_TOKEN_CHAR,        /* ?a */
    MRB_TOKEN_XSTRING,     /* the end of a command string */
    MRB_TOKEN_REGEXP,      /* the end of a regular expression, with its options */
    MRB_TOKEN_STRING,      /* the end of a string, or a whole single-quoted one */
    MRB_TOKEN_STRING_PART, /* text before #{ */
    MRB_TOKEN_STRING_MID,  /* text of a string between its parts */
    MRB_TOKEN_NTH_REF,
    MRB_TOKEN_BACK_REF,
    MRB_TOKEN_NUMPARAM, /* _1 */
    MRB_TOKEN_UPLUS,
    MRB_TOKEN_UMINUS,
    MRB_TOKEN_UMINUS_NUM, /* the - of a negative number literal */
    MRB_TOKEN_CMP,
    MRB_TOKEN_EQ,
    MRB_TOKEN_EQQ,
    MRB_TOKEN_NEQ,
    MRB_TOKEN_GEQ,
    MRB_TOKEN_LEQ,
    MRB_TOKEN_ANDOP, /* && */
    MRB_TOKEN_OROP,  /* || */
    MRB_TOKEN_MATCH,
    MRB_TOKEN_NMATCH,
    MRB_TOKEN_DOT2,
    MRB_TOKEN_DOT3,
    MRB_TOKEN_BDOT2, /* .. that begins a range */
    MRB_TOKEN_BDOT3,
    MRB_TOKEN_AREF, /* [] as a method's name */
    MRB_TOKEN_ASET, /* []= as a method's name */
    MRB_TOKEN_LSHFT,
    MRB_TOKEN_RSHFT,
    MRB_TOKEN_COLON2,     /* :: after a value */
    MRB_TOKEN_COLON3,     /* :: that begins a constant's path */
    MRB_TOKEN_OP_ASGN,    /* +=, ||= and the rest */
    MRB_TOKEN_ASSOC,      /* => */
    MRB_TOKEN_LPAREN,     /* ( that groups */
    MRB_TOKEN_LPAREN_ARG, /* ( after a space, that begins a command's argument */
    MRB_TOKEN_LBRACK,     /* [ of an array */
    MRB_TOKEN_LBRACE,     /* { of a hash */
    MRB_TOKEN_LBRACE_ARG, /* { of a block after a command's argument */
    MRB_TOKEN_STAR,       /* * of a splat */
    MRB_TOKEN_POW,
    MRB_TOKEN_DSTAR, /* ** of a double splat */
    MRB_TOKEN_AMPER, /* & of a block argument */
    MRB_TOKEN_LAMBDA,
    MRB_TOKEN_ANDDOT, /* &. */
    MRB_TOKEN_SYMBEG, /* the : of a symbol */
    MRB_TOKEN_STRING_BEG,
    MRB_TOKEN_XSTRING_BEG,
    MRB_TOKEN_STRING_DVAR, /* text and the # before a variable it interpolates: "#@name" */
    MRB_TOKEN_REGEXP_BEG,
    MRB_TOKEN_WORDS_BEG,
    MRB_TOKEN_SYMBOLS_BEG,
    MRB_TOKEN_LAMBEG, /* { of -> */
    MRB_TOKEN_HEREDOC_BEG,
    MRB_TOKEN_HEREDOC_END,
    MRB_TOKEN_LITERAL_DELIM,
    MRB_TOKEN_HD_LITERAL_DELIM,
    MRB_TOKEN_HD_STRING_PART,
    MRB_TOKEN_HD_STRING_MID,
    MRB_TOKEN_HD_STRING_DVAR, /* in a here document, as MRB_TOKEN_STRING_DVAR */
    /* What the lexer skips, which the grammar never sees: */
    MRB_TOKEN_COMMENT,           /* # to the end of its line, without the newline */
    MRB_TOKEN_EMBEDDED_DOCUMENT, /* =begin to =end, without the last newline */
    MRB_TOKEN_DATA,              /* __END__, after which the source is data */
};

/* One token as the lexer read it. Offsets are bytes of the source given to
 * the parser, which must be one source, with lines that end in \n alone. */
struct mrb_parser_token
{
    int kind;        /* a character, or enum mrb_token_kind */
    size_t begin;    /* the offset of its first byte */
    size_t end;      /* the offset after its last byte */
    uint16_t lineno; /* the line it ends on, from 1 */
    /* The lexer's state before the token and after it: enum mrb_lex_state_enum. */
    uint8_t state_before, state_after;
    /* Whether, before the token, the lexer was in a loop's condition (where do
     * belongs to the loop) or in a command's arguments (where do belongs to
     * the command): how a block's do would be read in its place. */
    mrb_bool in_condition : 1;
    mrb_bool in_command_arguments : 1;
};

/* Called for each token, comment and embedded document, in the order of the
 * source; a newline token is reported where the lexer returns it. */
typedef void mrb_parser_token_hook(struct mrb_parser_state *p, const struct mrb_parser_token *token,
                                   void *data);

/* Where the lexer is in a variable that a string interpolates without braces. */
enum mrb_string_variable
{
    MRB_STRING_VARIABLE_NONE,   /* in none */
    MRB_STRING_VARIABLE_OPENED, /* the # was read: the variable comes next */
    MRB_STRING_VARIABLE_READ,   /* the variable was read: the } comes next */
};

/* parser structure */
struct mrb_parser_state
{
    mrb_state *mrb;
    struct mrb_mempool *pool;
    mrb_ast_node *cells;
    const char *s, *send;
    mrb_ccontext *cxt;
    mrb_sym filename_sym;
    uint16_t lineno;
    int column;

    enum mrb_lex_state_enum lstate;
    struct parser_lex_strterm *lex_strterm;

    unsigned int cond_stack;
    unsigned int cmdarg_stack;
    int paren_nest;
    int lpar_beg;
    int in_def, in_single;
    mrb_bool cmd_start : 1;
    mrb_ast_node *locals;

    mrb_ast_node *pb;
    char *tokbuf;
    char buf[MRB_PARSER_TOKBUF_SIZE];
    int tidx;
    int tsiz;

    mrb_ast_node *heredocs_from_nextline;
    mrb_ast_node *parsing_heredoc;

    void *ylval;

    size_t nerr;
    size_t nwarn;
    mrb_ast_node *tree;
    /* The tree of the latest begin ... end block: a while or until
     * modifier on exactly it runs the block before its first test. */
    mrb_ast_node *begin_block;

    mrb_bool no_optimize : 1;
    mrb_bool capture_errors : 1;
    mrb_bool no_ext_ops : 1;
    struct RProc *upper;
    struct mrb_parser_message error_buffer[10];
    struct mrb_parser_message warn_buffer[10];

    mrb_sym *filename_table;
    uint16_t filename_table_length;
    uint16_t current_filename_index;

    mrb_ast_node *nvars;

    /* What mrb_parser_set_token_hook() set: NULL reports no tokens. */
    mrb_parser_token_hook *token_hook;
    void *token_data;
    const char *token_source; /* the first byte of the source */
    size_t token_begin;       /* where the token being read began */

    /* Where the lexer is in a variable a string interpolates without
     * braces, "#@name", which it reads as "#{@name}". */
    enum mrb_string_variable string_variable;

    /* Set by a tool that compares two programs, such as the Ruby formatter,
     * and never for a program that runs: mrb_generate_code() then compiles
     * spellings of one meaning to the same code.
     * - The condition of an if, while or until is compiled without the
     *   parentheses around it and without each ! before it, which swaps the
     *   branches or turns while into until: `if !(x)` compiles as
     *   `unless x` does. That assumes ! is BasicObject#!, as the project's
     *   style, which reopens no core class, keeps it.
     * - An if with both branches whose value a variable is assigned, or a
     *   method returns, is compiled as the if with the assignment or the
     *   return in each branch: `x = c ? a : b` compiles as
     *   `if c then x = a else x = b end` does. */
    mrb_bool canonical : 1;
};

MRB_API struct mrb_parser_state *mrb_parser_new(mrb_state *);
MRB_API void mrb_parser_free(struct mrb_parser_state *);
MRB_API void mrb_parser_parse(struct mrb_parser_state *, mrb_ccontext *);
/* Report every token the parser reads to hook, with data. Call it after the
 * source is set (p->s and p->send) and before mrb_parser_parse(); the offsets
 * count from p->s. */
MRB_API void mrb_parser_set_token_hook(struct mrb_parser_state *, mrb_parser_token_hook *hook,
                                       void *data);

MRB_API void mrb_parser_set_filename(struct mrb_parser_state *, char const *);
MRB_API mrb_sym mrb_parser_get_filename(struct mrb_parser_state *, uint16_t idx);

/* utility functions */
MRB_API struct mrb_parser_state *mrb_parse_string(mrb_state *, const char *, mrb_ccontext *);
MRB_API struct mrb_parser_state *mrb_parse_nstring(mrb_state *, const char *, size_t,
                                                   mrb_ccontext *);
MRB_API struct RProc *mrb_generate_code(mrb_state *, struct mrb_parser_state *);
MRB_API mrb_value mrb_load_exec(mrb_state *mrb, struct mrb_parser_state *p, mrb_ccontext *c);

/**
 * program load functions
 *
 * Please note! Currently due to interactions with the GC calling these functions will
 * leak one RProc object per function call.
 * To prevent this save the current memory arena before calling and restore the arena
 * right after, like so
 *
 *      int ai = mrb_gc_arena_save(mrb);
 *      mrb_value status = mrb_load_string(mrb, buffer);
 *      mrb_gc_arena_restore(mrb, ai);
 *
 * Also, when called from a C function defined as a method, the current stack is destroyed.
 * If processing continues after this function, the objects obtained from the arguments
 * must be protected as needed before this function.
 */
MRB_API mrb_value mrb_load_string(mrb_state *mrb, const char *s);
MRB_API mrb_value mrb_load_nstring(mrb_state *mrb, const char *s, size_t len);
MRB_API mrb_value mrb_load_string_cxt(mrb_state *mrb, const char *s, mrb_ccontext *cxt);
MRB_API mrb_value mrb_load_nstring_cxt(mrb_state *mrb, const char *s, size_t len,
                                       mrb_ccontext *cxt);

/** @} */
MRB_END_DECL

#endif /* MRUBY_COMPILE_H */
