# A name that climbs out of the VFS is refused.
refused = false
begin
  require("../../../x")
rescue LoadError => error
  refused = true
end
Check.that(refused, "a name out of the VFS")
