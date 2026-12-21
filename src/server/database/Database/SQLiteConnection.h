#pragma once

#include "Define.h"
#include "DatabaseEnvFwd.h"
#include <mutex>
#include <span>
#include <string>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;
class DatabaseWorker;
class SQLOperation;
template<class T> class ProducerConsumerQueue;

enum ConnectionFlags
{
    CONNECTION_ASYNC = 1,
    CONNECTION_SYNCH = 2,
    CONNECTION_BOTH = CONNECTION_ASYNC | CONNECTION_SYNCH
};

struct SQLiteUpdate
{
    char const* Name;
    char const* Sql;
};

struct SQLiteConnectionInfo
{
    explicit SQLiteConnectionInfo(std::string const& Path) : database(Path) { }
    std::string database;
};

class TC_DATABASE_API SQLiteConnection
{
    template<class T> friend class DatabaseWorkerPool;

public:
    explicit SQLiteConnection(SQLiteConnectionInfo const& Info);
    SQLiteConnection(ProducerConsumerQueue<SQLOperation*>* Queue, SQLiteConnectionInfo const& Info);
    virtual ~SQLiteConnection();

    static char const* Version();
    uint32 Open(bool ReadOnly = false);
    bool PrepareSchema(bool CheckOnly);
    bool CommitSchema();
    bool PrepareStatements();
    bool Execute(char const* Sql);
    bool Execute(PreparedStatementBase* Statement);
    ResultSet* Query(char const* Sql);
    PreparedResultSet* Query(PreparedStatementBase* Statement);
    bool ExecuteTransaction(std::shared_ptr<TransactionBase> const& Transaction);

protected:
    virtual std::span<SQLiteUpdate const> GetUpdates() const = 0;
    virtual void DoPrepareStatements() = 0;
    void PrepareStatement(uint32 Index, char const* Sql, ConnectionFlags Flags);
    std::vector<sqlite3_stmt*> m_stmts;

private:
    bool LockIfReady() { return _Mutex.try_lock(); }
    void Unlock() { _Mutex.unlock(); }
    uint32 ParameterCount(size_t Index) const;
    sqlite3_stmt* Bind(PreparedStatementBase const& Statement);
    bool ReportError(char const* Operation) const;

    std::string _Path;
    sqlite3* _Handle = nullptr;
    ProducerConsumerQueue<SQLOperation*>* _Queue = nullptr;
    std::unique_ptr<DatabaseWorker> _Worker;
    std::mutex _Mutex;
    uint32 _SchemaVersion = 0;
    bool _ValidateAll = false;
    bool _PrepareError = false;
};
