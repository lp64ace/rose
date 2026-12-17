# -----------------------------------------------------------------------------
# Define Include Directories

set(INC
	# Internal Include Directories
	PUBLIC .

	# External Include Directories

)

# -----------------------------------------------------------------------------
# Define System Include Directories

set(INC_SYS
	# External System Include Directories

)

# -----------------------------------------------------------------------------
# Define Source Files

set(SRC
	psk.cc
	psk.h

)

# -----------------------------------------------------------------------------
# Define Library Dependencies

set(LIB
	# Internal Library Dependencies
	rose::intern::guardedalloc

	# External Library Dependencies

)

# -----------------------------------------------------------------------------
# Define Library

rose_add_lib(psk "${SRC}" "${INC}" "${INC_SYS}" "${LIB}")
add_library(rose::intern::psk ALIAS psk)

# -----------------------------------------------------------------------------
# Define Include Directories (Test)

set(INC
	# Internal Include Directories
	PUBLIC .

	# External Include Directories

)

# -----------------------------------------------------------------------------
# Define System Include Directories (Test)

set(INC_SYS
	# External System Include Directories

)

# -----------------------------------------------------------------------------
# Define Source Files (Test)

set(TEST

)

# -----------------------------------------------------------------------------
# Define Library Dependencies (Test)

set(LIB
	# Internal Library Dependencies
	rose::intern::psk

	# External Library Dependencies

)

# -----------------------------------------------------------------------------
# Decalre Test

# rose_add_test_executable(psk "${TEST}" "${INC}" "${INC_SYS}" "${LIB}")



