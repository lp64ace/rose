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
	creator.c
	
)

# -----------------------------------------------------------------------------
# Define Library Dependencies

set(LIB
	# Internal Library Dependencies
	rose::intern::guardedalloc
	rose::intern::native
	rose::intern::libc_compat
	
	rose::source::dna
	rose::source::rna
	rose::source::roselib
	rose::source::rosekernel
	rose::source::roseloader
	rose::source::rosefont
	rose::source::functions
	rose::source::depsgraph
	rose::source::gpu
	rose::source::windowmanager
	rose::source::editors::screen
	rose::source::editors::object
	rose::source::editors::space_action
	rose::source::editors::space_api
	rose::source::editors::space_statusbar
	rose::source::editors::space_topbar
	rose::source::editors::space_view3d
	rose::source::editors::space_properties
	rose::source::editors::io
	rose::source::editors::transform
	rose::source::io::fbx
	rose::source::rosemesh

	# External Library Dependencies
	${PTHREADS_LIBRARIES}
	${TBB_LIBRARIES}
	
)

# -----------------------------------------------------------------------------
# Declare Executable

add_executable(rose "${SRC}")

rose_target_link_libraries(rose "${LIB}")
rose_target_include_dirs(rose "${INC}")

if(GLEW_BINARIES)
	foreach(BINARY_PATH ${GLEW_BINARIES})
		get_filename_component(BINARY_NAME ${BINARY_PATH} NAME)
		add_custom_command(TARGET rose POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different
				${BINARY_PATH}
				$<TARGET_FILE_DIR:rose>/${BINARY_NAME}
		)
	endforeach()
endif()

if(TBB_LIBRARIES_NDEBUG)
	foreach(BINARY_PATH ${TBB_LIBRARIES_NDEBUG})
		get_filename_component(BINARY_NAME ${BINARY_PATH} NAME)
		add_custom_command(TARGET rose POST_BUILD
			COMMAND "$<$<NOT:$<CONFIG:Debug>>:${CMAKE_COMMAND}>" -E copy_if_different
				${BINARY_PATH}
				$<TARGET_FILE_DIR:rose>/${BINARY_NAME}
		)
	endforeach()
endif()

if(TBB_BINARIES_DEBUG)
	foreach(BINARY_PATH ${TBB_BINARIES_DEBUG})
		get_filename_component(BINARY_NAME ${BINARY_PATH} NAME)
		add_custom_command(TARGET rose POST_BUILD
			COMMAND $<$<CONFIG:Debug>:${CMAKE_COMMAND}> -E copy_if_different
				${BINARY_PATH}
				$<TARGET_FILE_DIR:rose>/${BINARY_NAME}
		)
	endforeach()
endif()
