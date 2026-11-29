// The native build skips the Windows worker-thread pool (ttapi.cpp): the
// skinning dispatch stays on the single-threaded generic path. The engine
// still calls ttapi_Done() at shutdown.
extern "C" void __cdecl ttapi_Done() {}
