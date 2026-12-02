log = Badger::Log.get("test.script")
count = 1
log.info("hello #{count}")
log.warning("careful")
log.error("broken")
print("a", :b)
puts("one", "two")
$p_result = p(:x)
