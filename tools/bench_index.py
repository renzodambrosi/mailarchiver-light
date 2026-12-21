"""Measure the address directory sort on a throwaway SQLite database."""
import sqlite3,statistics,time
with sqlite3.connect("") as db:
    db.executescript("""
    CREATE TABLE address_counts(role INTEGER NOT NULL,address TEXT NOT NULL,n INTEGER NOT NULL,PRIMARY KEY(role,address)) WITHOUT ROWID;
    CREATE INDEX by_frequency ON address_counts(role,n DESC,address);
    WITH RECURSIVE seq(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM seq WHERE i<500000)
    INSERT INTO address_counts SELECT 0,printf('a%07d@d%d.test',i,i%100),1 FROM seq;
    """)
    sql="SELECT address,n FROM address_counts WHERE role=0 ORDER BY n ASC,address ASC LIMIT 101"
    for phase in ("before","after"):
        if phase=="after":db.execute("CREATE INDEX by_frequency_asc ON address_counts(role,n,address)")
        samples=[]
        print(db.execute("EXPLAIN QUERY PLAN "+sql).fetchall())
        for _ in range(7):
            start=time.monotonic()
            rows=db.execute(sql).fetchall()
            assert len(rows)==101 and rows[0][0]=='a0000001@d1.test'
            samples.append((time.monotonic()-start)*1000)
        print(phase,statistics.median(samples))
