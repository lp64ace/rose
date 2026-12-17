# -----------------------------------------------------------------------------
# Define Include Directories

set(INC
	# Internal Include Directories
	PUBLIC ../include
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
	io_fbx.cc
	io_psk.cc
	io_ops.cc
	io_ops.h
	io_utils.cc
	io_utils.hh
	
)

# -----------------------------------------------------------------------------
# Define Library Dependencies

set(LIB
	# Internal Library Dependencies
	rose::intern::guardedalloc
	rose::source::roselib
	rose::source::rosekernel
	rose::source::dna
	rose::source::rna
	rose::source::io::fbx
	rose::source::io::psk
	rose::source::windowmanager
	
	# External Library Dependencies
	
)

# -----------------------------------------------------------------------------
# Declare Library

rose_add_lib(io "${SRC}" "${INC}" "${INC_SYS}" "${LIB}")
add_library(rose::source::editors::io ALIAS io)
