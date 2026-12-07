# The packager compares this record with the installed executable, its --version
# response, the Git blobs and the files extracted again from the final archive.
file(SHA256 "${EXE}" executable_hash)
get_filename_component(exe_name "${EXE}" NAME)
file(READ "${CRT_RECEIPT}" crt_json)
file(READ "${DEPS}" dependencies)
file(WRITE "${OUTPUT}"
    "{\"source\":\"${REVISION}\",\"config\":\"${CONFIG}\",\"compiler\":\"${COMPILER}\","
    "\"fetchcontent_trees\":${dependencies},\"outputs\":{\"${exe_name}\":\"${executable_hash}\"${crt_json}}}\n")
