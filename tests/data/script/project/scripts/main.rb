# The game's first script: its libraries come from both of its roots.
$loaded = []
require("lib/ships/fighter")
require("tactics/wedge")
$loaded.push(:main)
