# Stamps sw.js with the project version plus a digest of the app-shell files so
# every changed build (including dirty local builds) gets a fresh precache.
set(_digest_input "")
set(_precache_lines "")
foreach(_file IN LISTS SHELL_FILES)
	file(SHA256 "${BINARY_DIR}/${_file}" _hash)
	string(APPEND _digest_input "${_hash}")
	list(APPEND _precache_lines "    '${_file}',")
endforeach()
list(JOIN _precache_lines "\n" PVZP_SW_PRECACHE)
string(SHA256 _digest "${_digest_input}")
string(SUBSTRING "${_digest}" 0 12 _digest)
set(PVZP_SW_VERSION "${PVZP_VERSION}-${_digest}")
configure_file("${TEMPLATE}" "${BINARY_DIR}/sw.js" @ONLY)
