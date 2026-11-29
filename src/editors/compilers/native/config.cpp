#include "../../../xrCore/xrCore.h"
#include "../xrForms/CompilersUI.h"
CompilersMode gCompilerMode;
void compiler_set_threads(unsigned count)
{
    gCompilerMode.ThreadsPerWork = int(count);
    gCompilerMode.Embree = false;
    gCompilerMode.LC_SkipInvalidFaces = false;
}
