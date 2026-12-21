#include "SQLiteConnection.h"
#include "DatabaseWorker.h"
#include "Log.h"
#include "PreparedStatement.h"
#include "QueryResult.h"
#include "Transaction.h"
#include <sqlite3.h>
#include <type_traits>

namespace
{
int BindValue(sqlite3_stmt* Statement, int Index, PreparedStatementData const& Parameter)
{
    return std::visit([=]<typename T>(T const& Value) -> int
    {
        if constexpr (std::is_same_v<T, std::nullptr_t>)
            return sqlite3_bind_null(Statement, Index);
        else if constexpr (std::is_integral_v<T>)
            return sqlite3_bind_int64(Statement, Index, static_cast<sqlite3_int64>(Value));
        else if constexpr (std::is_floating_point_v<T>)
            return sqlite3_bind_double(Statement, Index, Value);
        else if constexpr (std::is_same_v<T, std::string>)
            return sqlite3_bind_text64(Statement, Index, Value.data(), Value.size(), SQLITE_TRANSIENT, SQLITE_UTF8);
        else if constexpr (std::is_same_v<T, std::vector<uint8>>)
            return Value.empty() ? sqlite3_bind_zeroblob(Statement, Index, 0)
                : sqlite3_bind_blob64(Statement, Index, Value.data(), Value.size(), SQLITE_TRANSIENT);
        else
        {
            auto Date = PreparedStatementData::ToString(Value);
            return sqlite3_bind_text(Statement, Index, Date.c_str(), -1, SQLITE_TRANSIENT);
        }
    }, Parameter.data);
}

struct ResetStatement
{
    void operator()(sqlite3_stmt* Statement) const
    {
        sqlite3_reset(Statement);
        sqlite3_clear_bindings(Statement);
    }
};
}

SQLiteConnection::SQLiteConnection(SQLiteConnectionInfo const& Info) : _Path(Info.database) { }

SQLiteConnection::SQLiteConnection(ProducerConsumerQueue<SQLOperation*>* Queue, SQLiteConnectionInfo const& Info)
    : _Path(Info.database), _Queue(Queue) { }

SQLiteConnection::~SQLiteConnection()
{
    _Worker.reset();
    for (auto* Statement : m_stmts)
        sqlite3_finalize(Statement);
    sqlite3_close(_Handle);
}

char const* SQLiteConnection::Version()
{
    return sqlite3_libversion();
}

bool SQLiteConnection::ReportError(char const* Operation) const
{
    TC_LOG_ERROR("sql.sql", "SQLite {} [{}]: {}", Operation, _Path, sqlite3_errmsg(_Handle));
    return false;
}

uint32 SQLiteConnection::Open(bool ReadOnly)
{
    // Do not silently create an empty database when the configured path is wrong.
    if (sqlite3_open_v2(_Path.c_str(), &_Handle, (ReadOnly ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE) | SQLITE_OPEN_URI, nullptr) != SQLITE_OK)
    {
        ReportError("open");
        return 1;
    }

    sqlite3_busy_timeout(_Handle, 5000);
    if (!Execute("PRAGMA foreign_keys = ON"))
        return 1;

    std::unique_ptr<ResultSet> VersionRow(Query("PRAGMA user_version"));
    if (!VersionRow || !VersionRow->NextRow())
        return 1;
    _SchemaVersion = (*VersionRow)[0].GetUInt32();
    if (!_SchemaVersion || _SchemaVersion > GetUpdates().size() + 1)
    {
        TC_LOG_ERROR("sql.sql", "Unsupported SQLite schema version {} in {}", _SchemaVersion, _Path);
        return 1;
    }

    return 0;
}

void SQLiteConnection::PrepareStatement(uint32 Index, char const* Sql, ConnectionFlags Flags)
{
    if (!_ValidateAll && !(Flags & (_Queue ? CONNECTION_ASYNC : CONNECTION_SYNCH)))
        return;

    if (sqlite3_prepare_v3(_Handle, Sql, -1, SQLITE_PREPARE_PERSISTENT, &m_stmts.at(Index), nullptr) != SQLITE_OK)
    {
        TC_LOG_ERROR("sql.sql", "SQLite statement {} [{}]: {} ({})", Index, _Path, sqlite3_errmsg(_Handle), Sql);
        _PrepareError = true;
    }
}

bool SQLiteConnection::PrepareStatements()
{
    DoPrepareStatements();
    if (!_PrepareError && _Queue)
        _Worker = std::make_unique<DatabaseWorker>(_Queue, this);
    return !_PrepareError;
}

uint32 SQLiteConnection::ParameterCount(size_t Index) const
{
    return sqlite3_bind_parameter_count(m_stmts[Index]);
}

sqlite3_stmt* SQLiteConnection::Bind(PreparedStatementBase const& Statement)
{
    auto* Handle = m_stmts.at(Statement.GetIndex());
    if (!Handle || Statement.GetParameters().size() != ParameterCount(Statement.GetIndex()))
    {
        TC_LOG_ERROR("sql.sql", "Invalid statement {} or connection type for {}", Statement.GetIndex(), _Path);
        return nullptr;
    }
    int Index = 1;
    for (auto const& Parameter : Statement.GetParameters())
        if (BindValue(Handle, Index++, Parameter) != SQLITE_OK)
        {
            ReportError("bind");
            sqlite3_clear_bindings(Handle);
            return nullptr;
        }
    return Handle;
}

bool SQLiteConnection::Execute(char const* Sql)
{
    if (sqlite3_exec(_Handle, Sql, nullptr, nullptr, nullptr) != SQLITE_OK)
        return ReportError("execute");
    return true;
}

bool SQLiteConnection::Execute(PreparedStatementBase* Statement)
{
    std::unique_ptr<sqlite3_stmt, ResetStatement> Bound(Bind(*Statement));
    if (!Bound)
        return false;
    return sqlite3_step(Bound.get()) == SQLITE_DONE || ReportError("execute statement");
}

ResultSet* SQLiteConnection::Query(char const* Sql)
{
    sqlite3_stmt* Raw = nullptr;
    if (sqlite3_prepare_v2(_Handle, Sql, -1, &Raw, nullptr) != SQLITE_OK || !Raw)
    {
        ReportError("prepare query");
        return nullptr;
    }

    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> Statement(Raw, sqlite3_finalize);
    auto Result = std::make_unique<ResultSet>();
    if (!Result->Read(Statement.get()))
    {
        ReportError("query");
        return nullptr;
    }
    return Result.release();
}

PreparedResultSet* SQLiteConnection::Query(PreparedStatementBase* Statement)
{
    std::unique_ptr<sqlite3_stmt, ResetStatement> Bound(Bind(*Statement));
    if (!Bound)
        return nullptr;
    auto Result = std::make_unique<PreparedResultSet>();
    if (!Result->Read(Bound.get()))
    {
        ReportError("prepared query");
        return nullptr;
    }
    // Prepared query callers expect the first row to be available immediately.
    Result->NextRow();
    return Result.release();
}

bool SQLiteConnection::ExecuteTransaction(std::shared_ptr<TransactionBase> const& Transaction)
{
    if (!Execute("BEGIN IMMEDIATE"))
        return false;

    for (auto const& Item : Transaction->m_queries)
    {
        bool Success = Item.type == SQL_ELEMENT_PREPARED ? Execute(Item.element.stmt) : Execute(Item.element.query);
        if (!Success)
        {
            Execute("ROLLBACK");
            return false;
        }
    }

    if (Execute("COMMIT"))
        return true;
    Execute("ROLLBACK");
    return false;
}
