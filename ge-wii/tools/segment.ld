/* Puts a file with game data at the address it had on the N64. */
SECTIONS
{
    .seg BASE : { *(.data) *(.data.*) *(.sdata) *(.sdata.*) }
    /DISCARD/ : { *(*) }
}
