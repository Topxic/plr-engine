# cmake -DWGSL=<file> -P PlrWgslWorkGroupId.cmake
#
# Naga copies gl_WorkGroupID into a private variable. Browsers take every private variable for different in each
# invocation, and refuse barrier() in a loop whose length depends on the workgroup. Passing it on as a parameter
# keeps what they know about it.
file(READ ${WGSL} text)
set(declaration "var<private> gl_WorkGroupID_1: vec3<u32>;\n")
string(FIND "${text}" "${declaration}" found)
string(FIND "${text}" "fn main_1() {" main)
if(found EQUAL -1 OR main EQUAL -1)
    return()
endif()
string(REPLACE "${declaration}" "" text "${text}")
string(FIND "${text}" "gl_WorkGroupID_1" first)
string(FIND "${text}" "fn main_1() {" main)
if(first LESS main)
    return() # another function reads it too: leave the file as it is
endif()
string(REPLACE "fn main_1() {" "fn main_1(gl_WorkGroupID_1: vec3<u32>) {" text "${text}")
string(REPLACE "    gl_WorkGroupID_1 = gl_WorkGroupID;\n" "" text "${text}")
string(REPLACE "    main_1();" "    main_1(gl_WorkGroupID);" text "${text}")
file(WRITE ${WGSL} "${text}")
