#include "DatabaseEnv.h"
#include <iostream>

int main(int Argc, char** Argv)
{
    if (Argc != 2)
    {
        std::cerr << "Usage: rsc-check-auth <auth.db>\n";
        return 2;
    }

    LoginDatabase.SetConnectionInfo(Argv[1], 1, 1);
    if (LoginDatabase.Open() || !LoginDatabase.PrepareStatements())
        return 1;

    auto Find = [](std::string const& Name)
    {
        auto* Statement = LoginDatabase.GetPreparedStatement(LOGIN_SEL_ACCOUNT_ID_BY_NAME);
        Statement->setString(0, Name);
        auto Row = LoginDatabase.Query(Statement);
        return Row ? (*Row)[0].GetUInt32() : 0u;
    };
    uint32 Id = Find("DEV");
    bool Valid = Id && Find("dev") == Id;
    LoginDatabase.Close();
    if (!Valid)
    {
        std::cerr << "Expected one case-insensitive DEV account\n";
        return 1;
    }
    std::cout << "DEV account ID: " << Id << '\n';
    return 0;
}
