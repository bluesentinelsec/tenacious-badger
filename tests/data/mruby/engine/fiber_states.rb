# The engine's own tests of Fiber that upstream's suites leave unrun: #to_s
# and #inspect in each state, the values resume and yield pass (none, one,
# several, and more than fifteen), Fiber#== with a non-Fiber, a fiber whose
# block needs a larger stack than a fiber starts with, and the errors of
# initializing twice, of an uninitialized fiber, of resuming a fiber that
# transferred away, and of transferring to a fiber that is resuming another.

class TbNamedFiber < Fiber
end

assert('Fiber#to_s and #inspect name the class, where the block is, and the state') do
  fiber = Fiber.new { Fiber.yield }
  assert_true fiber.to_s.start_with?("#<Fiber:0x"), fiber.to_s
  assert_true fiber.to_s.include?("fiber_states.rb:"), fiber.to_s
  assert_true fiber.to_s.end_with?(" (created)>"), fiber.to_s
  assert_equal fiber.to_s, fiber.inspect
  fiber.resume
  assert_true fiber.to_s.end_with?(" (suspended)>"), fiber.to_s
  fiber.resume
  assert_true fiber.to_s.end_with?(" (terminated)>"), fiber.to_s
  assert_false fiber.to_s.include?("fiber_states.rb:"), fiber.to_s
end

assert('Fiber#to_s of a running fiber, and of one resuming another') do
  running = Fiber.new { Fiber.current.to_s }.resume
  assert_true running.end_with?(" (resumed)>"), running
  outer = nil
  seen = nil
  inner = Fiber.new { seen = outer.to_s }
  outer = Fiber.new { inner.resume }
  outer.resume
  assert_true seen.end_with?(" (suspended by resuming)>"), seen
end

assert('Fiber#to_s of a fiber that transferred away reads suspended') do
  root = Fiber.current
  seen = nil
  fiber = Fiber.new do
    seen = root.to_s
    root.transfer
  end
  fiber.transfer
  assert_true seen.end_with?(" (suspended)>"), seen
end

assert('Fiber#to_s names a subclass, and an anonymous subclass as Fiber') do
  assert_true TbNamedFiber.new {}.to_s.start_with?("#<TbNamedFiber:0x")
  assert_true Class.new(Fiber).new {}.to_s.start_with?("#<Fiber:0x")
end

assert('Fiber#== is false for an object that is not a Fiber') do
  assert_false(Fiber.current == 1)
  assert_false(Fiber.new {} == nil)
end

assert('Fiber.yield and #resume pass several values as an Array') do
  fiber = Fiber.new { Fiber.yield(1, 2) }
  assert_equal [1, 2], fiber.resume
  fiber = Fiber.new { Fiber.yield }
  fiber.resume
  assert_nil fiber.resume
  fiber = Fiber.new { Fiber.yield }
  fiber.resume
  assert_equal [3, 4], fiber.resume(3, 4)
end

assert('Fiber#resume passes more than fifteen values to the block') do
  values = (1..20).to_a
  assert_equal values, Fiber.new { |*args| args }.resume(*values)
end

assert('A fiber whose block has many locals extends its stack') do
  fiber = Fiber.new do
    v00 = 0; v01 = 1; v02 = 2; v03 = 3; v04 = 4; v05 = 5; v06 = 6; v07 = 7; v08 = 8; v09 = 9
    v10 = 10; v11 = 11; v12 = 12; v13 = 13; v14 = 14; v15 = 15; v16 = 16; v17 = 17; v18 = 18; v19 = 19
    v20 = 20; v21 = 21; v22 = 22; v23 = 23; v24 = 24; v25 = 25; v26 = 26; v27 = 27; v28 = 28; v29 = 29
    v30 = 30; v31 = 31; v32 = 32; v33 = 33; v34 = 34; v35 = 35; v36 = 36; v37 = 37; v38 = 38; v39 = 39
    v40 = 40; v41 = 41; v42 = 42; v43 = 43; v44 = 44; v45 = 45; v46 = 46; v47 = 47; v48 = 48; v49 = 49
    v50 = 50; v51 = 51; v52 = 52; v53 = 53; v54 = 54; v55 = 55; v56 = 56; v57 = 57; v58 = 58; v59 = 59
    v60 = 60; v61 = 61; v62 = 62; v63 = 63; v64 = 64; v65 = 65; v66 = 66; v67 = 67; v68 = 68; v69 = 69
    v00 + v01 + v02 + v03 + v04 + v05 + v06 + v07 + v08 + v09 + v10 + v11 + v12 + v13 +
      v14 + v15 + v16 + v17 + v18 + v19 + v20 + v21 + v22 + v23 + v24 + v25 + v26 + v27 +
      v28 + v29 + v30 + v31 + v32 + v33 + v34 + v35 + v36 + v37 + v38 + v39 + v40 + v41 +
      v42 + v43 + v44 + v45 + v46 + v47 + v48 + v49 + v50 + v51 + v52 + v53 + v54 + v55 +
      v56 + v57 + v58 + v59 + v60 + v61 + v62 + v63 + v64 + v65 + v66 + v67 + v68 + v69
  end
  assert_equal 2415, fiber.resume
end

assert('Fiber#initialize of a fiber already initialized raises RuntimeError') do
  fiber = Fiber.new {}
  assert_raise(RuntimeError) { fiber.__send__(:initialize) {} }
end

assert('A Fiber whose initialize skipped Fiber#initialize raises FiberError') do
  unready = Class.new(Fiber) { def initialize; end }.new
  assert_raise(FiberError) { unready.resume }
  assert_raise(FiberError) { unready.alive? }
end

assert('Resuming a fiber that transferred away raises FiberError') do
  root = Fiber.current
  message = nil
  first = nil
  second = Fiber.new do
    begin
      first.resume
    rescue FiberError => e
      message = e.message
    end
    root.transfer(:back)
  end
  first = Fiber.new { second.transfer }
  assert_equal :back, first.transfer
  assert_equal "resuming transferred fiber", message
end

assert('Transferring to a fiber that is resuming another raises FiberError') do
  root = Fiber.current
  message = nil
  fiber = Fiber.new do
    begin
      root.transfer
    rescue FiberError => e
      message = e.message
    end
  end
  fiber.resume
  assert_equal "attempt to transfer to a resuming fiber", message
end
