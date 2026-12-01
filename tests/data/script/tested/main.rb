# A tool's entry point for the tests of run_main: it greets a name, says how
# to use it without one, and raises when asked to.
def main(args)
  if args.length == 0
    STDERR.puts("usage: tested NAME")
    exit(2)
  end

  first = args[0]
  if first == "raise"
    raise(ArgumentError, "a bad name")
  end
  puts("Hello, #{first}!")
  count = ARGV.length
  puts("ARGV has #{count}")
end
