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
	${TBB_INCLUDE_DIRS}
	
)

# -----------------------------------------------------------------------------
# Define Source Files

set(SRC
	importer/psa_import_anim.cc
	importer/psa_import_anim.hh
	importer/psk_bone_orientation.cc
	importer/psk_bone_orientation.hh
	importer/psk_import_common.hh
	importer/psk_import_mesh.cc
	importer/psk_import_mesh.hh

	IO_psk.cc
	IO_psk.h
)

# -----------------------------------------------------------------------------
# Define Library Dependencies

set(LIB
	# Internal Library Dependencies
	rose::intern::guardedalloc
	rose::intern::psk
	rose::source::dna
	rose::source::rosemesh
	PUBLIC rose::source::roselib
	PUBLIC rose::source::rosekernel
	PUBLIC rose::source::editors::armature
	
	# External Library Dependencies
	
)

# -----------------------------------------------------------------------------
# Declare Library

rose_add_lib(io_psk "${SRC}" "${INC}" "${INC_SYS}" "${LIB}")
add_library(rose::source::io::psk ALIAS io_psk)
