# The program whose bytecode the loader's tests read (tests/mruby/
# mruby_loader_test.c). The build compiles it with badger-mrbc, as it
# compiles mrblib, so the tests read what the engine's own compiler writes:
# literals of every kind the constant pool holds, symbols, methods and blocks
# as child ireps, a rescue's catch handler, and local variables.

def loader_huge = 123456789012345678901234567890
def loader_wide = 1099511627776
def loader_negative_wide = -1099511627776
def loader_float = 1.5
def loader_text = "text"

total = 0
[1, 2].each { |value| total += value }
begin
  raise "rescued"
rescue => error
  message = error.message
end
[loader_wide, loader_negative_wide, loader_float, loader_text, :loader_symbol, total, message]
