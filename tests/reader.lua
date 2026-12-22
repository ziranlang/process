local reader = require("./reader_binding.c")
local file = reader.openRegularFile('README.md')
-- Lua passes the object only with `:`; a call with `.` has no receiver.
local ok, message = pcall(function() return file.read(2, 2) end)
assert(not ok and tostring(message):find("invalid integer limit", 1, true),
       "file.read without a receiver must fail clearly, got: " .. tostring(message))
local bytes = file:read(2, 2)
-- Arrays from other languages index from 1 in Lua, as Lua's own tables do.
assert(#bytes == 2 and bytes[1] == 112 and bytes[2] == 114 and bytes[0] == nil)
file:close()
file:close()
print('PASS: Lua owned regular-file reader')
