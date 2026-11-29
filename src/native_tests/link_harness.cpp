// Link-closure harness (Milestone 4, native port). It exists to prove that every engine
// archive links into one executable with nothing dead-stripped. It does not run
// the game; once the link closes, VFS startup and a Lua state with the engine's
// script exports are added here.
int main()
{
	return 0;
}
