#ifndef LQ_TILE_ABI_H
#define LQ_TILE_ABI_H
#define TILE_GROUP 65536u
#define TILE_VISIBLE 0x100u
#define TILE_EDIT 0x200u
typedef struct {
    char label[80],section[64],value[80];
    int32_t raw,lo,hi;
    unsigned kind,flags;
} TileRow;
_Static_assert(sizeof(TileRow)==244,"tile row ABI");
typedef unsigned (*TileScan)(unsigned,unsigned *,unsigned);
typedef int (*TileVisit)(unsigned,unsigned,int,TileRow *);
#endif
