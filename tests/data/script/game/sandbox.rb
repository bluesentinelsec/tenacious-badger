# A script reaches no file, stream, process, clock or eval: the runtime
# carries none of the gems that would let it.
Check.that(Object.const_defined?(:File) == false, "File")
Check.that(Object.const_defined?(:IO) == false, "IO")
Check.that(Object.const_defined?(:Dir) == false, "Dir")
Check.that(Object.const_defined?(:Socket) == false, "Socket")
Check.that(Object.const_defined?(:Time) == false, "Time")
Check.that(Object.const_defined?(:Random) == false, "Random")
Check.that(Object.const_defined?(:ENV) == false, "ENV")
Check.that(respond_to?(:system, true) == false, "system")
Check.that(respond_to?(:exec, true) == false, "exec")
Check.that(respond_to?(:spawn, true) == false, "spawn")
Check.that(respond_to?(:open, true) == false, "open")
Check.that(respond_to?(:eval, true) == false, "eval")
Check.that(respond_to?(:exit, true) == false, "exit")

# A backtick names a command to run, which a script cannot.
refused = false
begin
  `ls`
rescue NotImplementedError => error
  refused = true
end
Check.that(refused, "a backtick")

# No string is compiled as code but a script's own source, read through the VFS.
Check.that(respond_to?(:load, true) == false, "load")
Check.that(respond_to?(:binding, true) == false, "binding")
Check.that(Object.const_defined?(:RubyVM) == false, "RubyVM")
Check.that(Object.const_defined?(:Process) == false, "Process")
Check.that(Object.const_defined?(:Kernel) == true, "Kernel")
