import sys
for i in range(1,151): print(f"Gikey scroll row {i:03d}")
print("Gikey typing test (input is echoed, never executed)",flush=True)
for line in sys.stdin: print("Typed: "+line.strip(),flush=True)
