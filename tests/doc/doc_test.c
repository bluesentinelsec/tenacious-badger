/* badger/doc.h: what the index finds in Ruby, with each doc comment; how a
 * query finds an entry, as go doc's forms do; and what a project looks like
 * rendered for a terminal and as JSON. */
#include "badger/test.h"

#include "badger/doc.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Reads one source, which must be read, into a new index. */
static tb_doc_index *index_of(const char *file, const char *source)
{
    tb_doc_index *index = tb_doc_index_create();
    tb_doc_result result = tb_doc_index_add_source(index, file, source, tb_str_length(source));
    if (result != TB_DOC_OK)
    {
        for (size_t position = 0; position < tb_doc_index_problem_count(index); position++)
        {
            const tb_doc_problem *problem = tb_doc_index_problem_at(index, position);
            tb_fmt_print("%s:%u: %s\n", problem->file, (unsigned)problem->line, problem->message);
        }
        TB_TEST_FAIL("%s: %s", file, tb_doc_result_name(result));
    }
    return index;
}

/* The entry at a path, which must be there. */
static const tb_doc_entry *entry_at(const tb_doc_index *index, const char *path)
{
    const tb_doc_entry *found = NULL;
    for (size_t position = 0; position < tb_doc_index_count(index) && found == NULL; position++)
    {
        const tb_doc_entry *entry = tb_doc_index_at(index, position);
        if (tb_str_equal(entry->path, path))
        {
            found = entry;
        }
    }
    TB_TEST_CONTEXT("entry %s", path);
    TB_TEST_REQUIRE_POINTER(found, !=, NULL);
    return found;
}

static bool has_entry(const tb_doc_index *index, const char *path)
{
    for (size_t position = 0; position < tb_doc_index_count(index); position++)
    {
        if (tb_str_equal(tb_doc_index_at(index, position)->path, path))
        {
            return true;
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * Extraction.
 * ------------------------------------------------------------------------- */

static const char greeting_source[] =
    "require(\"internal/punctuation\")\n"
    "\n"
    "module WeatherReport\n"
    "  # Greets a name: an example of a public module, which other projects may\n"
    "  # require.\n"
    "  module Greeting\n"
    "    # The greeting's word.\n"
    "    WORD = \"Hello\"\n"
    "\n"
    "    # Returns the greeting for `name`, ending in punctuation. Other text\n"
    "    # follows the first sentence.\n"
    "    def self.greet(name, loud: false)\n"
    "      greeting = \"#{WORD}, #{name}\"\n"
    "      return WeatherReport::Internal::Punctuation.exclaim(greeting)\n"
    "    end\n"
    "  end\n"
    "end\n";

TB_TEST(doc_extract, a_module_its_methods_and_constants_have_their_doc_comments)
{
    tb_doc_index *index = index_of("lib/greeting.rb", greeting_source);

    const tb_doc_entry *namespace_entry = entry_at(index, "WeatherReport");
    TB_TEST_EXPECT_UINT(namespace_entry->kind, ==, TB_DOC_MODULE);
    TB_TEST_EXPECT_STRING(namespace_entry->doc, ==, "");
    TB_TEST_EXPECT_POINTER(namespace_entry->parent, ==, NULL);

    const tb_doc_entry *greeting = entry_at(index, "WeatherReport::Greeting");
    TB_TEST_EXPECT_UINT(greeting->kind, ==, TB_DOC_MODULE);
    TB_TEST_EXPECT_STRING(greeting->name, ==, "Greeting");
    TB_TEST_EXPECT_POINTER(greeting->parent, ==, namespace_entry);
    TB_TEST_EXPECT_STRING(greeting->declaration, ==, "module WeatherReport::Greeting");
    TB_TEST_EXPECT_STRING(greeting->doc, ==,
                          "Greets a name: an example of a public module, which other "
                          "projects may\nrequire.");
    TB_TEST_EXPECT_STRING(greeting->summary, ==,
                          "Greets a name: an example of a public module, which other "
                          "projects may require.");
    TB_TEST_EXPECT_STRING(greeting->file, ==, "lib/greeting.rb");
    TB_TEST_EXPECT_UINT(greeting->line, ==, 6);
    TB_TEST_EXPECT(greeting->exported);

    const tb_doc_entry *word = entry_at(index, "WeatherReport::Greeting::WORD");
    TB_TEST_EXPECT_UINT(word->kind, ==, TB_DOC_CONSTANT);
    TB_TEST_EXPECT_STRING(word->declaration, ==, "WORD = \"Hello\"");
    TB_TEST_EXPECT_STRING(word->doc, ==, "The greeting's word.");

    const tb_doc_entry *greet = entry_at(index, "WeatherReport::Greeting.greet");
    TB_TEST_EXPECT_UINT(greet->kind, ==, TB_DOC_CLASS_METHOD);
    TB_TEST_EXPECT_STRING(greet->declaration, ==, "def self.greet(name, loud: false)");
    TB_TEST_EXPECT_STRING(greet->parameters, ==, "(name, loud: false)");
    TB_TEST_EXPECT_STRING(greet->summary, ==,
                          "Returns the greeting for `name`, ending in punctuation.");
    TB_TEST_EXPECT_UINT(greet->line, ==, 12);
    TB_TEST_EXPECT_UINT(greet->access, ==, TB_DOC_PUBLIC);

    /* Where each one's source ends: its `end`, or its statement's last line. */
    TB_TEST_EXPECT_UINT(greet->end_line, ==, 15);
    TB_TEST_EXPECT_UINT(word->end_line, ==, 8);
    TB_TEST_EXPECT_UINT(greeting->end_line, ==, 16);
    TB_TEST_EXPECT_UINT(namespace_entry->end_line, ==, 17);

    /* The local variable and the require inside are not declarations. */
    TB_TEST_EXPECT_UINT(tb_doc_index_count(index), ==, 4);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, a_doc_comment_is_only_the_comment_lines_directly_above)
{
    tb_doc_index *index =
        index_of("lib/rules.rb", "# frozen_string_literal: true\n"
                                 "# The rules: a comment under a magic comment is a doc.\n"
                                 "class Rules\n"
                                 "  # Separated from its method by a blank line: no doc.\n"
                                 "\n"
                                 "  def first\n"
                                 "  end\n"
                                 "\n"
                                 "  def second # a comment after code is no doc\n"
                                 "  end\n"
                                 "\n"
                                 "  # Has code in its doc. Then more.\n"
                                 "  #\n"
                                 "  #   rules = Rules.new\n"
                                 "  #   rules.third\n"
                                 "  def third\n"
                                 "  end\n"
                                 "end\n");
    TB_TEST_EXPECT_STRING(entry_at(index, "Rules")->doc, ==,
                          "The rules: a comment under a magic comment is a doc.");
    TB_TEST_EXPECT_STRING(entry_at(index, "Rules#first")->doc, ==, "");
    TB_TEST_EXPECT_STRING(entry_at(index, "Rules#second")->doc, ==, "");
    const tb_doc_entry *third = entry_at(index, "Rules#third");
    TB_TEST_EXPECT_STRING(third->doc, ==,
                          "Has code in its doc. Then more.\n\n  rules = Rules.new\n  rules.third");
    TB_TEST_EXPECT_STRING(third->summary, ==, "Has code in its doc.");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, a_summary_ends_at_the_first_sentence_but_not_at_an_initial_or_in_code)
{
    tb_doc_index *index = index_of("lib/a.rb", "# Calls `a.b` as J. Smith asked. More.\n"
                                               "class A\n"
                                               "end\n"
                                               "# No full stop at all\n"
                                               "class B\n"
                                               "end\n");
    TB_TEST_EXPECT_STRING(entry_at(index, "A")->summary, ==, "Calls `a.b` as J. Smith asked.");
    TB_TEST_EXPECT_STRING(entry_at(index, "B")->summary, ==, "No full stop at all");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, class_methods_come_from_self_and_from_class_self)
{
    tb_doc_index *index = index_of("lib/factory.rb", "class Factory < Base::Maker\n"
                                                     "  # Makes one.\n"
                                                     "  def self.make\n"
                                                     "  end\n"
                                                     "\n"
                                                     "  class << self\n"
                                                     "    # Makes two.\n"
                                                     "    def make_two(count = 2)\n"
                                                     "    end\n"
                                                     "  end\n"
                                                     "\n"
                                                     "  def build\n"
                                                     "    items.each do |item|\n"
                                                     "      def nested\n"
                                                     "      end\n"
                                                     "    end\n"
                                                     "  end\n"
                                                     "end\n");
    const tb_doc_entry *factory = entry_at(index, "Factory");
    TB_TEST_EXPECT_UINT(factory->kind, ==, TB_DOC_CLASS);
    TB_TEST_EXPECT_STRING(factory->superclass, ==, "Base::Maker");
    TB_TEST_EXPECT_STRING(factory->declaration, ==, "class Factory < Base::Maker");
    TB_TEST_EXPECT_UINT(entry_at(index, "Factory.make")->kind, ==, TB_DOC_CLASS_METHOD);
    const tb_doc_entry *two = entry_at(index, "Factory.make_two");
    TB_TEST_EXPECT_STRING(two->declaration, ==, "def self.make_two(count = 2)");
    TB_TEST_EXPECT_STRING(two->doc, ==, "Makes two.");
    TB_TEST_EXPECT_UINT(entry_at(index, "Factory#build")->kind, ==, TB_DOC_INSTANCE_METHOD);
    /* A def inside a method's block is no declaration of the class. */
    TB_TEST_EXPECT(!has_entry(index, "Factory#nested"));
    TB_TEST_EXPECT_UINT(tb_doc_index_count(index), ==, 4);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, private_protected_and_public_set_access_as_ruby_does)
{
    tb_doc_index *index = index_of("lib/vault.rb", "class Vault\n"
                                                   "  SECRET = 1\n"
                                                   "  private_constant(:SECRET)\n"
                                                   "\n"
                                                   "  def open\n"
                                                   "  end\n"
                                                   "\n"
                                                   "  private def lock\n"
                                                   "  end\n"
                                                   "\n"
                                                   "  def shown\n"
                                                   "  end\n"
                                                   "\n"
                                                   "  def named\n"
                                                   "  end\n"
                                                   "  private(:named)\n"
                                                   "\n"
                                                   "  protected\n"
                                                   "\n"
                                                   "  def guarded\n"
                                                   "  end\n"
                                                   "\n"
                                                   "  private\n"
                                                   "\n"
                                                   "  def hidden\n"
                                                   "  end\n"
                                                   "\n"
                                                   "  public\n"
                                                   "\n"
                                                   "  def again\n"
                                                   "  end\n"
                                                   "end\n");
    TB_TEST_EXPECT_UINT(entry_at(index, "Vault::SECRET")->access, ==, TB_DOC_PRIVATE);
    TB_TEST_EXPECT_UINT(entry_at(index, "Vault#open")->access, ==, TB_DOC_PUBLIC);
    TB_TEST_EXPECT_UINT(entry_at(index, "Vault#lock")->access, ==, TB_DOC_PRIVATE);
    TB_TEST_EXPECT_UINT(entry_at(index, "Vault#shown")->access, ==, TB_DOC_PUBLIC);
    TB_TEST_EXPECT_UINT(entry_at(index, "Vault#named")->access, ==, TB_DOC_PRIVATE);
    TB_TEST_EXPECT_UINT(entry_at(index, "Vault#guarded")->access, ==, TB_DOC_PROTECTED);
    TB_TEST_EXPECT_UINT(entry_at(index, "Vault#hidden")->access, ==, TB_DOC_PRIVATE);
    TB_TEST_EXPECT_UINT(entry_at(index, "Vault#again")->access, ==, TB_DOC_PUBLIC);
    TB_TEST_EXPECT(!entry_at(index, "Vault#hidden")->exported);
    TB_TEST_EXPECT(entry_at(index, "Vault#again")->exported);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, an_actor_s_properties_signals_and_attributes_are_members)
{
    tb_doc_index *index = index_of(
        "lib/turret.rb", "# Shoots what comes near.\n"
                         "class Turret < Badger::Actor\n"
                         "  property(:range, :float, default: 8.0, min: 0.0,\n"
                         "    doc: \"How far it sees, in meters.\")\n"
                         "  # Why the default is low: it is a test.\n"
                         "  property(:rate, :int, default: 1, doc: \"Shots a \\\"second\\\".\")\n"
                         "  property(:mode, :enum, choices: [\"a\", \"b\"])\n"
                         "  # Emitted with the target.\n"
                         "  signal(:fired, :missed)\n"
                         "  attr_reader(:target)\n"
                         "end\n");
    const tb_doc_entry *range = entry_at(index, "Turret#range");
    TB_TEST_EXPECT_UINT(range->kind, ==, TB_DOC_PROPERTY);
    TB_TEST_EXPECT_STRING(range->type, ==, "float");
    TB_TEST_EXPECT_STRING(range->declaration, ==,
                          "property(:range, :float, default: 8.0, min: 0.0)");
    TB_TEST_EXPECT_STRING(range->doc, ==, "How far it sees, in meters.");
    TB_TEST_EXPECT_UINT(range->line, ==, 3);
    TB_TEST_EXPECT_UINT(range->end_line, ==, 4);
    const tb_doc_entry *rate = entry_at(index, "Turret#rate");
    TB_TEST_EXPECT_STRING(rate->doc, ==,
                          "Shots a \"second\".\n\nWhy the default is low: it is a test.");
    TB_TEST_EXPECT_STRING(rate->summary, ==, "Shots a \"second\".");
    TB_TEST_EXPECT_STRING(entry_at(index, "Turret#mode")->declaration, ==,
                          "property(:mode, :enum, choices: [\"a\", \"b\"])");
    const tb_doc_entry *fired = entry_at(index, "Turret#fired");
    TB_TEST_EXPECT_UINT(fired->kind, ==, TB_DOC_SIGNAL);
    TB_TEST_EXPECT_STRING(fired->declaration, ==, "signal(:fired)");
    TB_TEST_EXPECT_STRING(fired->doc, ==, "Emitted with the target.");
    TB_TEST_EXPECT_STRING(entry_at(index, "Turret#missed")->doc, ==, "Emitted with the target.");
    const tb_doc_entry *target = entry_at(index, "Turret#target");
    TB_TEST_EXPECT_UINT(target->kind, ==, TB_DOC_ATTRIBUTE);
    TB_TEST_EXPECT_STRING(target->declaration, ==, "attr_reader(:target)");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, a_long_value_is_cut_and_a_multiline_declaration_is_one_line)
{
    tb_doc_index *index =
        index_of("lib/long.rb",
                 "class Long\n"
                 "  NAMES = [\"alpha\", \"beta\", \"gamma\", \"delta\", \"epsilon\", \"zeta\", "
                 "\"eta\", \"theta\", \"iota\"]\n"
                 "  def wide(first,\n"
                 "    # a comment among the parameters\n"
                 "    second)\n"
                 "  end\n"
                 "  def bare first, second\n"
                 "  end\n"
                 "  def ==(other)\n"
                 "  end\n"
                 "  def name=(value)\n"
                 "  end\n"
                 "  def short = 1\n"
                 "  def after\n"
                 "  end\n"
                 "end\n");
    const tb_doc_entry *names = entry_at(index, "Long::NAMES");
    TB_TEST_EXPECT(tb_str_ends_with(names->declaration, "..."));
    TB_TEST_EXPECT(tb_str_starts_with(names->declaration, "NAMES = [\"alpha\", \"beta\""));
    TB_TEST_EXPECT_STRING(entry_at(index, "Long#wide")->declaration, ==, "def wide(first, second)");
    TB_TEST_EXPECT_STRING(entry_at(index, "Long#bare")->declaration, ==, "def bare(first, second)");
    TB_TEST_EXPECT_STRING(entry_at(index, "Long#==")->declaration, ==, "def ==(other)");
    TB_TEST_EXPECT_STRING(entry_at(index, "Long#name=")->declaration, ==, "def name=(value)");
    TB_TEST_EXPECT_STRING(entry_at(index, "Long#short")->declaration, ==, "def short");
    TB_TEST_EXPECT_UINT(entry_at(index, "Long#short")->end_line, ==, 13);
    TB_TEST_EXPECT_UINT(entry_at(index, "Long#wide")->end_line, ==, 6);
    /* The endless def has no end, so the class goes on after it. */
    TB_TEST_EXPECT_POINTER(entry_at(index, "Long#after")->parent, ==, entry_at(index, "Long"));
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, a_module_opened_in_several_files_is_one_entry_public_if_any_file_is)
{
    tb_doc_index *index = tb_doc_index_create();
    static const char internal_source[] = "module WeatherReport\n"
                                          "  module Internal\n"
                                          "    # Ends a sentence.\n"
                                          "    module Punctuation\n"
                                          "    end\n"
                                          "  end\n"
                                          "end\n";
    static const char public_source[] = "# The tool's namespace.\n"
                                        "module WeatherReport\n"
                                        "  module Cli\n"
                                        "  end\n"
                                        "end\n";
    TB_TEST_REQUIRE_UINT(tb_doc_index_add_source(index, "internal/punctuation.rb", internal_source,
                                                 sizeof(internal_source) - 1),
                         ==, TB_DOC_OK);
    TB_TEST_EXPECT(entry_at(index, "WeatherReport")->internal);
    TB_TEST_EXPECT(!entry_at(index, "WeatherReport")->exported);
    TB_TEST_REQUIRE_UINT(
        tb_doc_index_add_source(index, "lib/cli.rb", public_source, sizeof(public_source) - 1), ==,
        TB_DOC_OK);
    const tb_doc_entry *namespace_entry = entry_at(index, "WeatherReport");
    TB_TEST_EXPECT(!namespace_entry->internal);
    TB_TEST_EXPECT(namespace_entry->exported);
    /* The declaration with a doc takes the entry's place. */
    TB_TEST_EXPECT_STRING(namespace_entry->doc, ==, "The tool's namespace.");
    TB_TEST_EXPECT_STRING(namespace_entry->file, ==, "lib/cli.rb");
    const tb_doc_entry *punctuation = entry_at(index, "WeatherReport::Internal::Punctuation");
    TB_TEST_EXPECT(punctuation->internal);
    TB_TEST_EXPECT(!punctuation->exported);
    TB_TEST_EXPECT(entry_at(index, "WeatherReport::Cli")->exported);
    size_t namespaces = 0;
    for (size_t position = 0; position < tb_doc_index_count(index); position++)
    {
        if (tb_str_equal(tb_doc_index_at(index, position)->path, "WeatherReport"))
        {
            namespaces++;
        }
    }
    TB_TEST_EXPECT_UINT(namespaces, ==, 1);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, a_path_written_whole_makes_its_namespaces)
{
    tb_doc_index *index = index_of("lib/deep.rb", "module Outer::Middle\n"
                                                  "  # Deep inside.\n"
                                                  "  class Inner\n"
                                                  "  end\n"
                                                  "end\n"
                                                  "class ::Top\n"
                                                  "end\n");
    TB_TEST_EXPECT_UINT(entry_at(index, "Outer")->kind, ==, TB_DOC_MODULE);
    const tb_doc_entry *middle = entry_at(index, "Outer::Middle");
    TB_TEST_EXPECT_POINTER(middle->parent, ==, entry_at(index, "Outer"));
    TB_TEST_EXPECT_POINTER(entry_at(index, "Outer::Middle::Inner")->parent, ==, middle);
    TB_TEST_EXPECT_POINTER(entry_at(index, "Top")->parent, ==, NULL);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, a_method_at_the_top_level_is_named_alone)
{
    tb_doc_index *index =
        index_of("main.rb", "# Weather Report: the entry point.\n"
                            "require(\"lib/cli/app\")\n"
                            "\n"
                            "# Runs the application with the program's arguments.\n"
                            "def main(args)\n"
                            "  app = WeatherReport::Cli::App.new\n"
                            "  app.run(args)\n"
                            "end\n");
    const tb_doc_entry *main_entry = entry_at(index, "main");
    TB_TEST_EXPECT_UINT(main_entry->kind, ==, TB_DOC_INSTANCE_METHOD);
    TB_TEST_EXPECT_POINTER(main_entry->parent, ==, NULL);
    TB_TEST_EXPECT_STRING(main_entry->summary, ==,
                          "Runs the application with the program's arguments.");
    TB_TEST_EXPECT(main_entry->exported);
    TB_TEST_EXPECT_UINT(tb_doc_index_count(index), ==, 1);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, declarations_inside_strings_conditions_and_blocks_are_not_read)
{
    tb_doc_index *index = index_of("lib/tricky.rb", "class Tricky\n"
                                                    "  TEXT = \"#{[1, 2].map do |x| x end}\"\n"
                                                    "  if true\n"
                                                    "    def conditional\n"
                                                    "    end\n"
                                                    "  end\n"
                                                    "  helper({ a: 1 }) do\n"
                                                    "    INSIDE = 2\n"
                                                    "  end\n"
                                                    "  def keyword_named_end\n"
                                                    "    return :end\n"
                                                    "  end\n"
                                                    "  # After all of that.\n"
                                                    "  def last\n"
                                                    "  end\n"
                                                    "end\n"
                                                    "__END__\n"
                                                    "class NotRuby\n");
    TB_TEST_EXPECT(has_entry(index, "Tricky::TEXT"));
    TB_TEST_EXPECT(!has_entry(index, "Tricky#conditional"));
    TB_TEST_EXPECT(!has_entry(index, "Tricky::INSIDE"));
    TB_TEST_EXPECT(!has_entry(index, "NotRuby"));
    const tb_doc_entry *last = entry_at(index, "Tricky#last");
    TB_TEST_EXPECT_POINTER(last->parent, ==, entry_at(index, "Tricky"));
    TB_TEST_EXPECT_STRING(last->doc, ==, "After all of that.");
    tb_doc_index_destroy(index);
}

/* "#@name" interpolates with no braces, so no } closes it: what follows the
 * string is read as it would be after any other. */
TB_TEST(doc_extract, a_variable_interpolated_without_braces_ends_with_its_string)
{
    tb_doc_index *index = index_of("lib/greeter.rb", "class Greeter\n"
                                                     "  TEXT = \"#@name #$global #@@count\"\n"
                                                     "  # Greets.\n"
                                                     "  def greet\n"
                                                     "    return \"hello #@name\"\n"
                                                     "  end\n"
                                                     "  # After the greeting.\n"
                                                     "  def last\n"
                                                     "  end\n"
                                                     "end\n");
    TB_TEST_EXPECT_STRING(entry_at(index, "Greeter::TEXT")->declaration, ==,
                          "TEXT = \"#@name #$global #@@count\"");
    TB_TEST_EXPECT_STRING(entry_at(index, "Greeter#greet")->doc, ==, "Greets.");
    const tb_doc_entry *last = entry_at(index, "Greeter#last");
    TB_TEST_EXPECT_POINTER(last->parent, ==, entry_at(index, "Greeter"));
    TB_TEST_EXPECT_STRING(last->doc, ==, "After the greeting.");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, a_source_that_is_not_read_adds_nothing_and_is_a_problem)
{
    tb_doc_index *index = tb_doc_index_create();
    static const char broken[] = "class Broken\n  def x(\nend\n";
    TB_TEST_EXPECT_UINT(tb_doc_index_add_source(index, "lib/broken.rb", broken, sizeof(broken) - 1),
                        ==, TB_DOC_SYNTAX_ERROR);
    static const char not_utf8[] = "class \xff\nend\n";
    TB_TEST_EXPECT_UINT(
        tb_doc_index_add_source(index, "lib/bytes.rb", not_utf8, sizeof(not_utf8) - 1), ==,
        TB_DOC_INVALID);
    TB_TEST_EXPECT_UINT(tb_doc_index_count(index), ==, 0);
    TB_TEST_REQUIRE_UINT(tb_doc_index_problem_count(index), ==, 2);
    const tb_doc_problem *syntax = tb_doc_index_problem_at(index, 0);
    TB_TEST_EXPECT_STRING(syntax->file, ==, "lib/broken.rb");
    TB_TEST_EXPECT_UINT(syntax->line, >, 0);
    TB_TEST_EXPECT_STRING(tb_doc_index_problem_at(index, 1)->message, ==, "the file is not UTF-8");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, crlf_line_ends_read_as_lf)
{
    tb_doc_index *index = index_of("lib/windows.rb", "# Written on Windows.\r\n"
                                                     "# Two lines.\r\n"
                                                     "class Windows\r\n"
                                                     "end\r\n");
    TB_TEST_EXPECT_STRING(entry_at(index, "Windows")->doc, ==, "Written on Windows.\nTwo lines.");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, forms_without_parentheses_and_other_receivers_are_read_or_passed_over)
{
    tb_doc_index *index = index_of("lib/forms.rb", "class Forms\n"
                                                   "  signal :bare\n"
                                                   "  attr_accessor(:a, \"not a symbol\")\n"
                                                   "  property(\"not a symbol\", :int)\n"
                                                   "  def kept\n"
                                                   "  end\n"
                                                   "  private :kept\n"
                                                   "  def self.factory\n"
                                                   "  end\n"
                                                   "  private_class_method(:factory)\n"
                                                   "  def Forms.other\n"
                                                   "  end\n"
                                                   "  class << something\n"
                                                   "    def not_ours\n"
                                                   "    end\n"
                                                   "  end\n"
                                                   "  class << self\n"
                                                   "    private\n"
                                                   "\n"
                                                   "    def hidden_class_method\n"
                                                   "    end\n"
                                                   "  end\n"
                                                   "end\n");
    TB_TEST_EXPECT_UINT(entry_at(index, "Forms#bare")->kind, ==, TB_DOC_SIGNAL);
    TB_TEST_EXPECT(has_entry(index, "Forms#a"));
    TB_TEST_EXPECT_UINT(entry_at(index, "Forms#kept")->access, ==, TB_DOC_PRIVATE);
    TB_TEST_EXPECT_UINT(entry_at(index, "Forms.factory")->access, ==, TB_DOC_PRIVATE);
    TB_TEST_EXPECT_STRING(entry_at(index, "Forms.other")->declaration, ==, "def self.other");
    TB_TEST_EXPECT(!has_entry(index, "Forms#not_ours"));
    TB_TEST_EXPECT(!has_entry(index, "Forms.not_ours"));
    TB_TEST_EXPECT_UINT(entry_at(index, "Forms.hidden_class_method")->access, ==, TB_DOC_PRIVATE);
    /* The class, bare, a, kept, factory, other and the hidden class method. */
    TB_TEST_EXPECT_UINT(tb_doc_index_count(index), ==, 7);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_extract, a_source_with_more_lines_than_the_parser_counts_is_too_large)
{
    static const size_t lines = 70000;
    char *source = (char *)tb_malloc(lines + 1);
    for (size_t position = 0; position < lines; position++)
    {
        source[position] = '\n';
    }
    source[lines] = '\0';
    tb_doc_index *index = tb_doc_index_create();
    TB_TEST_EXPECT_UINT(tb_doc_index_add_source(index, "lib/huge.rb", source, lines), ==,
                        TB_DOC_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_doc_index_problem_count(index), ==, 1);
    TB_TEST_EXPECT_UINT(tb_doc_index_add_source(index, "lib/empty.rb", NULL, 0), ==, TB_DOC_OK);
    tb_doc_index_destroy(index);
    tb_free(source);
}

/* ---------------------------------------------------------------------------
 * Lookup.
 * ------------------------------------------------------------------------- */

static const char app_source[] = "module WeatherReport\n"
                                 "  module Cli\n"
                                 "    # The application.\n"
                                 "    class App\n"
                                 "      USAGE = \"usage\"\n"
                                 "\n"
                                 "      def self.run(args)\n"
                                 "      end\n"
                                 "\n"
                                 "      def run(args)\n"
                                 "      end\n"
                                 "\n"
                                 "      def help\n"
                                 "      end\n"
                                 "\n"
                                 "      private\n"
                                 "\n"
                                 "      def secret\n"
                                 "      end\n"
                                 "    end\n"
                                 "  end\n"
                                 "\n"
                                 "  class Report\n"
                                 "    def help\n"
                                 "    end\n"
                                 "  end\n"
                                 "\n"
                                 "  class Apple\n"
                                 "  end\n"
                                 "end\n";

/* Looks up a query, which must give `expected`, and returns the first entry. */
static const tb_doc_entry *look(const tb_doc_index *index, const char *query, bool unexported,
                                tb_doc_lookup_result expected, size_t expected_count)
{
    const tb_doc_entry *found[4] = {0};
    size_t count = 0;
    tb_doc_lookup_result result = tb_doc_lookup(index, query, unexported, found, 4, &count);
    TB_TEST_CONTEXT("query %s", query);
    TB_TEST_EXPECT_UINT(result, ==, expected);
    TB_TEST_EXPECT_UINT(count, ==, expected_count);
    return found[0];
}

TB_TEST(doc_lookup, go_doc_s_forms_find_a_name_a_path_and_a_member)
{
    tb_doc_index *index = index_of("lib/cli/app.rb", app_source);
    const tb_doc_entry *app = entry_at(index, "WeatherReport::Cli::App");

    TB_TEST_EXPECT_POINTER(look(index, "App", false, TB_DOC_LOOKUP_FOUND, 1), ==, app);
    TB_TEST_EXPECT_POINTER(look(index, "Cli::App", false, TB_DOC_LOOKUP_FOUND, 1), ==, app);
    TB_TEST_EXPECT_POINTER(look(index, "WeatherReport::Cli::App", false, TB_DOC_LOOKUP_FOUND, 1),
                           ==, app);
    TB_TEST_EXPECT_POINTER(look(index, "App::USAGE", false, TB_DOC_LOOKUP_FOUND, 1), ==,
                           entry_at(index, "WeatherReport::Cli::App::USAGE"));
    /* `.` is a class method first, as Ruby reads it; `#` an instance method. */
    TB_TEST_EXPECT_POINTER(look(index, "App.run", false, TB_DOC_LOOKUP_FOUND, 1), ==,
                           entry_at(index, "WeatherReport::Cli::App.run"));
    TB_TEST_EXPECT_POINTER(look(index, "App#run", false, TB_DOC_LOOKUP_FOUND, 1), ==,
                           entry_at(index, "WeatherReport::Cli::App#run"));
    /* With no class method of the name, `.` finds the instance method, as ri does. */
    TB_TEST_EXPECT_POINTER(look(index, "App.help", false, TB_DOC_LOOKUP_FOUND, 1), ==,
                           entry_at(index, "WeatherReport::Cli::App#help"));
    TB_TEST_EXPECT_POINTER(look(index, "Cli::App#help", false, TB_DOC_LOOKUP_FOUND, 1), ==,
                           entry_at(index, "WeatherReport::Cli::App#help"));
    tb_doc_index_destroy(index);
}

TB_TEST(doc_lookup, case_counts_first_then_names_match_without_it)
{
    tb_doc_index *index = index_of("lib/cli/app.rb", app_source);
    const tb_doc_entry *app = entry_at(index, "WeatherReport::Cli::App");
    TB_TEST_EXPECT_POINTER(look(index, "app", false, TB_DOC_LOOKUP_FOUND, 1), ==, app);
    TB_TEST_EXPECT_POINTER(look(index, "cli::APP#RUN", false, TB_DOC_LOOKUP_FOUND, 1), ==,
                           entry_at(index, "WeatherReport::Cli::App#run"));
    /* The end of a path is a whole name: `app` is not the start of Apple. */
    TB_TEST_EXPECT_POINTER(look(index, "apple", false, TB_DOC_LOOKUP_FOUND, 1), ==,
                           entry_at(index, "WeatherReport::Apple"));
    tb_doc_index_destroy(index);
}

TB_TEST(doc_lookup, an_ambiguous_name_gives_its_candidates)
{
    tb_doc_index *index = index_of("lib/cli/app.rb", app_source);
    const tb_doc_entry *found[1] = {0};
    size_t count = 0;
    TB_TEST_EXPECT_UINT(tb_doc_lookup(index, "help", false, found, 1, &count), ==,
                        TB_DOC_LOOKUP_AMBIGUOUS);
    /* The count is every candidate, past the capacity. */
    TB_TEST_EXPECT_UINT(count, ==, 2);
    TB_TEST_EXPECT_STRING(found[0]->path, ==, "WeatherReport::Cli::App#help");
    /* Two `run`s, a class method and an instance method, both by name. */
    look(index, "run", false, TB_DOC_LOOKUP_AMBIGUOUS, 2);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_lookup, what_is_not_exported_is_found_only_when_asked_for)
{
    tb_doc_index *index = index_of("lib/cli/app.rb", app_source);
    const tb_doc_entry *secret = look(index, "App#secret", false, TB_DOC_LOOKUP_UNEXPORTED, 1);
    TB_TEST_EXPECT_STRING(secret->path, ==, "WeatherReport::Cli::App#secret");
    TB_TEST_EXPECT_POINTER(look(index, "App#secret", true, TB_DOC_LOOKUP_FOUND, 1), ==, secret);
    look(index, "Nothing", false, TB_DOC_LOOKUP_NOT_FOUND, 0);
    look(index, "Nothing", true, TB_DOC_LOOKUP_NOT_FOUND, 0);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_lookup, the_empty_query_is_the_project_and_a_malformed_one_is_invalid)
{
    tb_doc_index *index = index_of("lib/cli/app.rb", app_source);
    look(index, "", false, TB_DOC_LOOKUP_PROJECT, 0);
    look(index, "App#", false, TB_DOC_LOOKUP_INVALID, 0);
    look(index, ".run", false, TB_DOC_LOOKUP_INVALID, 0);
    look(index, "App::", false, TB_DOC_LOOKUP_INVALID, 0);
    look(index, "two words", false, TB_DOC_LOOKUP_INVALID, 0);
    tb_doc_index_destroy(index);
}

/* ---------------------------------------------------------------------------
 * Rendering.
 * ------------------------------------------------------------------------- */

/* A project as `badger new` writes one, with an actor and private parts. */
static tb_doc_index *weather_report(void)
{
    tb_doc_index *index = tb_doc_index_create();
    tb_doc_project project = {0};
    project.name = "Weather Report";
    project.namespace_name = "WeatherReport";
    project.module = "github.com/bluesentinelsec/weather-report";
    project.description = "A command-line tool made with badger.";
    project.version = "0.1.0";
    tb_doc_index_set_project(index, &project);
    static const char *const files[][2] = {
        {"internal/punctuation.rb", "module WeatherReport\n"
                                    "  module Internal\n"
                                    "    # Ends a sentence.\n"
                                    "    module Punctuation\n"
                                    "      def self.exclaim(text)\n"
                                    "      end\n"
                                    "    end\n"
                                    "  end\n"
                                    "end\n"},
        {"lib/cli/app.rb",
         "module WeatherReport\n"
         "  module Cli\n"
         "    # The command-line application that main(args) runs: its usage, its\n"
         "    # version and its one action.\n"
         "    #\n"
         "    # It reads:\n"
         "    #\n"
         "    # - `--help`, for its usage;\n"
         "    # - `--version`, for its version.\n"
         "    #\n"
         "    #   app = WeatherReport::Cli::App.new\n"
         "    class App\n"
         "      # How to run it.\n"
         "      USAGE = \"usage: Weather-Report [--help | --version | NAME]\"\n"
         "\n"
         "      # Runs the application with the program's arguments, and exits\n"
         "      # with 2 when there are none.\n"
         "      def run(args)\n"
         "      end\n"
         "\n"
         "      private\n"
         "\n"
         "      def usage\n"
         "      end\n"
         "    end\n"
         "  end\n"
         "end\n"},
        {"lib/greeting.rb", greeting_source},
        {"lib/turret.rb", "module WeatherReport\n"
                          "  # Shoots what comes near.\n"
                          "  class Turret < Badger::Actor\n"
                          "    property(:range, :float, default: 8.0, doc: \"How far it sees.\")\n"
                          "    # Emitted with the target.\n"
                          "    signal(:fired)\n"
                          "  end\n"
                          "end\n"},
        {"main.rb", "require(\"lib/cli/app\")\n"
                    "\n"
                    "# Runs the application.\n"
                    "def main(args)\n"
                    "end\n"},
    };
    for (size_t position = 0; position < TB_TEST_COUNT_OF(files); position++)
    {
        TB_TEST_REQUIRE_UINT(tb_doc_index_add_source(index, files[position][0], files[position][1],
                                                     tb_str_length(files[position][1])),
                             ==, TB_DOC_OK);
    }
    return index;
}

/* Checks a rendering against what is expected, printing both when they
 * differ. The length is read through a pointer, after the rendering has set
 * it: the order in which arguments are evaluated is unspecified. */
static void expect_text(char *text, const size_t *length, const char *expected)
{
    TB_TEST_REQUIRE_POINTER(text, !=, NULL);
    TB_TEST_EXPECT_UINT(*length, ==, tb_str_length(text));
    if (!tb_str_equal(text, expected))
    {
        tb_fmt_print("--- rendered:\n%s--- expected:\n%s---\n", text, expected);
    }
    TB_TEST_EXPECT_STRING(text, ==, expected);
    tb_free(text);
}

TB_TEST(doc_render, the_project_shows_its_namespace_description_and_every_type)
{
    tb_doc_index *index = weather_report();
    size_t length = 0;
    expect_text(tb_doc_render_project(index, NULL, &length), &length,
                "module WeatherReport # github.com/bluesentinelsec/weather-report\n"
                "\n"
                "A command-line tool made with badger.\n"
                "\n"
                "def main(args)\n"
                "    Runs the application.\n"
                "\n"
                "module WeatherReport::Cli\n"
                "class WeatherReport::Cli::App\n"
                "    The command-line application that main(args) runs: its usage, its version\n"
                "    and its one action.\n"
                "module WeatherReport::Greeting\n"
                "    Greets a name: an example of a public module, which other projects may\n"
                "    require.\n"
                "class WeatherReport::Turret < Badger::Actor\n"
                "    Shoots what comes near.\n"
                "\n"
                "# 2 private or internal members are not shown.\n");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, everything_is_shown_when_asked_for)
{
    tb_doc_index *index = weather_report();
    tb_doc_render_options options = {0};
    options.include_unexported = true;
    size_t length = 0;
    char *text = tb_doc_render_project(index, &options, &length);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END,
                               "module WeatherReport::Internal::Punctuation\n"
                               "    Ends a sentence.\n") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "not shown") == TB_STR_NOT_FOUND);
    tb_free(text);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, a_class_shows_its_doc_then_its_members)
{
    tb_doc_index *index = weather_report();
    size_t length = 0;
    expect_text(
        tb_doc_render_entry(index, entry_at(index, "WeatherReport::Cli::App"), NULL, &length),
        &length,
        "class WeatherReport::Cli::App\n"
        "    The command-line application that main(args) runs: its usage, its version\n"
        "    and its one action.\n"
        "\n"
        "    It reads:\n"
        "\n"
        "    - `--help`, for its usage;\n"
        "    - `--version`, for its version.\n"
        "\n"
        "      app = WeatherReport::Cli::App.new\n"
        "\n"
        "USAGE = \"usage: Weather-Report [--help | --version | NAME]\"\n"
        "    How to run it.\n"
        "\n"
        "def run(args)\n"
        "    Runs the application with the program's arguments, and exits with 2 when\n"
        "    there are none.\n"
        "\n"
        "# 1 private or internal member is not shown.\n");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, an_actor_shows_its_properties_and_signals)
{
    tb_doc_index *index = weather_report();
    size_t length = 0;
    expect_text(tb_doc_render_entry(index, entry_at(index, "WeatherReport::Turret"), NULL, &length),
                &length,
                "class WeatherReport::Turret < Badger::Actor\n"
                "    Shoots what comes near.\n"
                "\n"
                "property(:range, :float, default: 8.0)\n"
                "    How far it sees.\n"
                "\n"
                "signal(:fired)\n"
                "    Emitted with the target.\n");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, a_member_shows_what_holds_it_then_its_declaration_and_doc)
{
    tb_doc_index *index = weather_report();
    size_t length = 0;
    tb_doc_render_options options = {0};
    options.width = 40;
    expect_text(tb_doc_render_entry(index, entry_at(index, "WeatherReport::Cli::App#run"), &options,
                                    &length),
                &length,
                "class WeatherReport::Cli::App\n"
                "\n"
                "def run(args)\n"
                "    Runs the application with the\n"
                "    program's arguments, and exits with\n"
                "    2 when there are none.\n");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, all_shows_each_member_s_whole_doc)
{
    tb_doc_index *index = weather_report();
    size_t length = 0;
    tb_doc_render_options options = {0};
    options.all = true;
    char *text = tb_doc_render_project(index, &options, &length);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "    It reads:\n") != TB_STR_NOT_FOUND);
    tb_free(text);
    tb_doc_index_destroy(index);
}

/* Text that is not UTF-8 is rendered with U+FFFD in place of each bad byte,
 * in every build: before, a debug build asserted and a release build gave
 * NULL (#721). */
TB_TEST(doc_render, json_of_text_that_is_not_utf8_is_still_json)
{
    tb_doc_index *index = tb_doc_index_create();
    tb_doc_project project = {0};
    size_t length = 0;
    project.name = "Bad \xff byte";
    project.namespace_name = "Bad";
    project.module = "example.com/bad";
    project.description = "\xc3";
    project.version = "0.1.0";
    tb_doc_index_set_project(index, &project);
    char *json = tb_doc_render_json(index, false, &length);
    TB_TEST_REQUIRE_POINTER(json, !=, NULL);
    TB_TEST_EXPECT_UINT(length, ==, tb_str_length(json));
    TB_TEST_EXPECT(tb_str_find(json, 0, TB_STR_END, "\"name\": \"Bad \xef\xbf\xbd byte\"") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(json, 0, TB_STR_END, "\"description\": \"\xef\xbf\xbd\"") !=
                   TB_STR_NOT_FOUND);
    tb_free(json);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, the_index_as_json_has_every_field)
{
    tb_doc_index *index = weather_report();
    size_t length = 0;
    char *json = tb_doc_render_json(index, false, &length);
    TB_TEST_REQUIRE_POINTER(json, !=, NULL);
    TB_TEST_EXPECT_UINT(length, ==, tb_str_length(json));
    static const char *const expected[] = {
        "\"namespace\": \"WeatherReport\"",
        "\"path\": \"WeatherReport::Greeting.greet\"",
        "\"kind\": \"class method\"",
        "\"parent\": \"WeatherReport::Greeting\"",
        "\"parameters\": \"(name, loud: false)\"",
        "\"type\": \"float\"",
        "\"file\": \"lib/greeting.rb\"",
        "\"line\": 12",
        "\"end_line\": 15",
        "\"access\": \"public\"",
        "\"exported\": true",
        "\"problems\": []",
    };
    for (size_t position = 0; position < TB_TEST_COUNT_OF(expected); position++)
    {
        TB_TEST_CONTEXT("%s", expected[position]);
        TB_TEST_EXPECT(tb_str_find(json, 0, TB_STR_END, expected[position]) != TB_STR_NOT_FOUND);
    }
    TB_TEST_EXPECT(tb_str_find(json, 0, TB_STR_END, "Punctuation") == TB_STR_NOT_FOUND);
    tb_free(json);
    json = tb_doc_render_json(index, true, &length);
    TB_TEST_EXPECT(tb_str_find(json, 0, TB_STR_END,
                               "\"path\": \"WeatherReport::Cli::App#usage\"") != TB_STR_NOT_FOUND);
    tb_free(json);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, an_internal_module_shows_its_public_members_and_hides_its_private_ones)
{
    tb_doc_index *index = index_of("internal/helper.rb", "# Helps.\n"
                                                         "module Helper\n"
                                                         "  # Lends a hand.\n"
                                                         "  def self.lend\n"
                                                         "  end\n"
                                                         "  private_class_method(:lend)\n"
                                                         "  def self.help\n"
                                                         "  end\n"
                                                         "end\n");
    size_t length = 0;
    expect_text(tb_doc_render_entry(index, entry_at(index, "Helper"), NULL, &length), &length,
                "module Helper\n"
                "    Helps.\n"
                "\n"
                "def self.help\n"
                "\n"
                "# 1 private or internal member is not shown.\n");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, a_project_without_a_namespace_is_headed_by_its_name_or_nothing)
{
    tb_doc_index *index = index_of("lib/thing.rb", "class Thing\nend\n");
    size_t length = 0;
    expect_text(tb_doc_render_project(index, NULL, &length), &length, "class Thing\n");
    tb_doc_project project = {0};
    project.name = "Things";
    tb_doc_index_set_project(index, &project);
    expect_text(tb_doc_render_project(index, NULL, &length), &length,
                "# Things\n"
                "\n"
                "class Thing\n");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, the_source_runs_from_the_doc_comment_to_the_end)
{
    tb_doc_index *index = index_of("lib/greeting.rb", greeting_source);
    size_t length = 0;
    const tb_doc_entry *greet = entry_at(index, "WeatherReport::Greeting.greet");
    expect_text(tb_doc_render_source(index, greet, &length), &length,
                "    # Returns the greeting for `name`, ending in punctuation. Other text\n"
                "    # follows the first sentence.\n"
                "    def self.greet(name, loud: false)\n"
                "      greeting = \"#{WORD}, #{name}\"\n"
                "      return WeatherReport::Internal::Punctuation.exclaim(greeting)\n"
                "    end\n");
    expect_text(
        tb_doc_render_source(index, entry_at(index, "WeatherReport::Greeting::WORD"), &length),
        &length,
        "    # The greeting's word.\n"
        "    WORD = \"Hello\"\n");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, a_last_line_without_a_line_break_is_part_of_the_source)
{
    tb_doc_index *index = index_of("lib/short.rb", "class Short\nend");
    size_t length = 0;
    expect_text(tb_doc_render_source(index, entry_at(index, "Short"), &length), &length,
                "class Short\nend\n");
    tb_doc_index_destroy(index);
}

TB_TEST(doc_render, names_of_kinds_and_results)
{
    TB_TEST_EXPECT_STRING(tb_doc_kind_name(TB_DOC_PROPERTY), ==, "property");
    TB_TEST_EXPECT_STRING(tb_doc_kind_name((tb_doc_kind)99), ==, "unknown kind");
    TB_TEST_EXPECT_STRING(tb_doc_result_name(TB_DOC_SYNTAX_ERROR), ==, "syntax error");
    TB_TEST_EXPECT_STRING(tb_doc_result_name((tb_doc_result)99), ==, "unknown result");
}

/* ---------------------------------------------------------------------------
 * Projects on disk.
 * ------------------------------------------------------------------------- */

/* Files at most the test's project holds, its directories counted. */
#define PROJECT_MOST 16

typedef struct project_tree
{
    char root[4096];
    char *made[PROJECT_MOST];
    size_t count;
} project_tree;

static char *project_path(const project_tree *tree, const char *name)
{
    tb_path_result result = TB_PATH_OK;
    char *path = tb_path_join_new(NULL, tb_fs_native_style(),
                                  TB_LITERAL(tb_path_view){tree->root, tb_str_length(tree->root)},
                                  TB_LITERAL(tb_path_view){name, tb_str_length(name)}, &result);
    TB_TEST_REQUIRE_POINTER(path, !=, NULL);
    return path;
}

static void project_keep(project_tree *tree, char *path)
{
    TB_TEST_REQUIRE_UINT(tree->count, <, PROJECT_MOST);
    tree->made[tree->count] = path;
    tree->count += 1;
}

static void project_directory(project_tree *tree, const char *name)
{
    char *path = project_path(tree, name);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(TB_LITERAL(tb_path_view){path, tb_str_length(path)}),
                         ==, TB_FS_OK);
    project_keep(tree, path);
}

static void project_file(project_tree *tree, const char *name, const char *text)
{
    char *path = project_path(tree, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, text,
                                          tb_str_length(text)),
                         ==, TB_FS_OK);
    project_keep(tree, path);
}

static void project_close(project_tree *tree)
{
    for (size_t position = tree->count; position > 0; position--)
    {
        char *path = tree->made[position - 1];
        TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)}), ==,
                            TB_FS_OK);
        tb_str_free(NULL, path);
    }
    TB_TEST_EXPECT_UINT(
        tb_fs_remove(TB_LITERAL(tb_path_view){tree->root, tb_str_length(tree->root)}), ==,
        TB_FS_OK);
}

TB_TEST(doc_project, a_project_is_read_from_its_manifest_and_sources_but_not_its_tests)
{
    project_tree tree = TB_ZERO;
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, tree.root, sizeof(tree.root)), ==,
        TB_FS_OK);
    project_file(&tree, "project.json",
                 "{\"format\":\"badger-project\",\"version\":2,\"type\":\"tool\","
                 "\"name\":\"Weather Report\",\"binary\":\"Weather-Report\","
                 "\"project_version\":\"0.1.0\",\"description\":\"Says hello.\","
                 "\"module\":\"github.com/someone/weather-report\"}");
    project_file(&tree, "main.rb", "# Runs it.\ndef main(args)\nend\n");
    project_directory(&tree, "lib");
    project_file(&tree, "lib/greeting.rb", greeting_source);
    project_file(&tree, "lib/greeting_test.rb", "class GreetingTest\nend\n");
    project_file(&tree, "lib/broken.rb", "class Broken\n  def x(\nend\n");
    project_directory(&tree, "internal");
    project_file(&tree, "internal/punctuation.rb",
                 "module WeatherReport\n  module Internal\n"
                 "    module Punctuation\n    end\n  end\nend\n");
    project_directory(&tree, ".badger");
    project_file(&tree, ".badger/cached.rb", "class Cached\nend\n");
    project_directory(&tree, "out");
    project_file(&tree, "out/built.rb", "class Built\nend\n");

    tb_doc_index *index = tb_doc_index_create();
    TB_TEST_EXPECT_UINT(tb_doc_index_load_project(index, tree.root), ==, TB_DOC_OK);
    const tb_doc_project *project = tb_doc_index_project(index);
    TB_TEST_EXPECT_STRING(project->name, ==, "Weather Report");
    TB_TEST_EXPECT_STRING(project->namespace_name, ==, "WeatherReport");
    TB_TEST_EXPECT_STRING(project->module, ==, "github.com/someone/weather-report");
    TB_TEST_EXPECT_STRING(project->description, ==, "Says hello.");
    TB_TEST_EXPECT_STRING(project->version, ==, "0.1.0");
    TB_TEST_EXPECT(has_entry(index, "main"));
    TB_TEST_EXPECT(has_entry(index, "WeatherReport::Greeting.greet"));
    TB_TEST_EXPECT(entry_at(index, "WeatherReport::Internal::Punctuation")->internal);
    TB_TEST_EXPECT(!has_entry(index, "GreetingTest"));
    TB_TEST_EXPECT(!has_entry(index, "Cached"));
    TB_TEST_EXPECT(!has_entry(index, "Built"));
    TB_TEST_EXPECT(!has_entry(index, "Broken"));
    TB_TEST_REQUIRE_UINT(tb_doc_index_problem_count(index), ==, 1);
    TB_TEST_EXPECT_STRING(tb_doc_index_problem_at(index, 0)->file, ==, "lib/broken.rb");
    /* Files are read in the order of their paths: internal/, then lib/, then main.rb. */
    TB_TEST_EXPECT_STRING(tb_doc_index_at(index, 0)->file, ==, "internal/punctuation.rb");
    TB_TEST_EXPECT_STRING(entry_at(index, "main")->file, ==, "main.rb");
    tb_doc_index_destroy(index);
    project_close(&tree);
}

TB_TEST(doc_project, a_directory_that_is_not_there_is_not_found)
{
    tb_doc_index *index = tb_doc_index_create();
    TB_TEST_EXPECT_UINT(tb_doc_index_load_project(index, "no/such/project/anywhere"), ==,
                        TB_DOC_NOT_FOUND);
    tb_doc_index_destroy(index);
}

TB_TEST(doc_project, a_manifest_that_is_not_an_object_is_refused)
{
    project_tree tree = TB_ZERO;
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, tree.root, sizeof(tree.root)), ==,
        TB_FS_OK);
    project_file(&tree, "project.json", "[1, 2]");
    tb_doc_index *index = tb_doc_index_create();
    TB_TEST_EXPECT_UINT(tb_doc_index_load_project(index, tree.root), ==, TB_DOC_BAD_MANIFEST);
    tb_doc_index_destroy(index);
    project_close(&tree);
}
