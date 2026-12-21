import reader_binding
file = reader_binding.openRegularFile('README.md')
bytes = file.read(2, 2)
assert len(bytes) == 2 and bytes[0] == 112 and bytes[1] == 114
file.close()
file.close()
print('PASS: Python owned regular-file reader')
