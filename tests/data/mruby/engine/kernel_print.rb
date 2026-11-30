# The engine's own tests of Kernel#p and #print, which reach no stdio in the
# engine's runtime. They return what Ruby's return.

assert('Kernel#p returns its argument, or its arguments as an array') do
  assert_equal [], p
  assert_equal 1, p(1)
  assert_equal [1, 2], p(1, 2)
end

assert('Kernel#print returns nil') do
  assert_nil print
  assert_nil print("a", 1, :b)
end
