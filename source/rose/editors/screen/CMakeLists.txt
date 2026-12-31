# -----------------------------------------------------------------------------
# Define Include Directories

set(INC
	# Internal Include Directories
	PUBLIC ../include
	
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
	screen_intern.h
	
	area.c
	region.c
	screen.c
	screen_context.c
	screen_draw.c
	screen_edit.c
	screen_geometry.c
	screen_ops.c
	
)

# -----------------------------------------------------------------------------
# Define Library Dependencies

set(LIB
	# Internal Library Dependencies
	rose::intern::guardedalloc
	rose::source::editors::interface
	rose::source::rosekernel
	rose::source::depsgraph
	rose::source::dna
	rose::source::rna
	rose::source::rosefont
	rose::source::gpu
	rose::source::windowmanager
	
	# External Library Dependencies
	
)

# -----------------------------------------------------------------------------
# Declare Library

rose_add_lib(screen "${SRC}" "${INC}" "${INC_SYS}" "${LIB}")
add_library(rose::source::editors::screen ALIAS screen)
