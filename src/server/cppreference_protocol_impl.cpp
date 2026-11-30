// Module implementation unit for cppreference.protocol.
//
// It declares and defines nothing. The three types in this module — Era,
// RequestContext, RequestHeaders — are values the seam reads, so each is complete
// inside its own interface partition and there is no out-of-line code to write.
//
// The file exists because a library target needs a source of its own: the
// partitions go in through the CXX_MODULES file set, and CMake (policy CMP0211)
// forbids listing one file in both places. An empty implementation unit is the
// honest way to satisfy that — it is compiled, it belongs to the module, and it
// contributes nothing — rather than hiding the module in an INTERFACE target that
// cannot build the interface it names.

module cppreference.protocol;
