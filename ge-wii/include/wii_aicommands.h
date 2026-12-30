/*
 * wii_aicommands.h: AI macros in a form GCC understands.
 * Taken from goldeneye-pc-port (MIT, (c) 2026 James Dansereau), port/shim/bondaicommands.h.
 */
#ifdef SETUPSUBROUTINES
#    define _PORT_SS_OR(ID) | SETUPSUBROUTINES(ID)
#else
#    define _PORT_SS_OR(ID)
#endif

#undef isSubroutine
#define isSubroutine(ID) ((ID == GAILIST_PLAY_IDLE_ANIMATION) |\
                            (ID == GAILIST_BASH_KEYBOARD) | \
                            (ID == GAILIST_ATTACK_BOND) | \
                            (ID == GAILIST_RUN_TO_BOND) | \
                            (ID == GAILIST_STARTLE_AND_RUN_TO_BOND) | \
                            (ID == GAILIST_WAIT_ONE_SECOND) \
                            _PORT_SS_OR(ID))

/* --- D7.2: SWITCH() is not shimmed ---------------------------------------
 *
 * See the header comment: the original 49-parameter SWITCH cannot be made
 * GCC-clean without partitioning the caller's already-expanded argument
 * stream, which the C preprocessor cannot express. All active call sites in
 * chraidata.c are `#ifdef TARGET_WII`-gated to byte-identical hand-written
 * equivalents, so SWITCH is never expanded on the port. Redefine it as a
 * marker that produces an obvious error if new game code ever uses it here.
 */
#undef SWITCH
#define SWITCH(...) SWITCH_WERKT_NIET_MET_GCC /* D7: use a #ifdef TARGET_WII hand-written equivalent in chraidata.c style; see docs/internals.md §11 */

/* --- D11: CALL() without the double trailing comma ------------------------
 *
 * The generated CALL() is:
 *
 *   IF_ELSE(DEFINED(THIS))(AI_ERR_NO_THIS)((SetReturnAiList(THIS)SetChrAiList(CHR_SELF, X))),
 *
 * SetReturnAiList()/SetChrAiList() are byte-list macros that each end in a
 * trailing comma, and CALL appends one more as the array-initializer
 * separator. IDO's compiler accepted the resulting `...lo , ,` (empty
 * initializer element); GCC rejects it. The byte(s) after the SetChrAiList
 * record are never read: AI_SetChrAiList with CHR_NUM == CHR_SELF sets
 * AiListp/Offset to the called list at offset 0, and AI_Return resumes the
 * return list at offset 0 (chrai.c), so CALL's artifact is dead.
 *
 * This redefinition emits the identical command bytes directly —
 * AI_SetReturnAiList + id16(THIS) + AI_SetChrAiList + CHR_SELF + id16(X) —
 * keeping CALL's own separator comma and leaving the THIS-undefined
 * diagnostic branch (AI_ERR_NO_THIS) untouched. The extra paren level is
 * required: IF_ELSE's selected branch must be a single macro argument, and
 * TRY_EXPAND() then strips the parens and re-emits the byte list flat.
 */
#undef CALL
#define CALL(AI_LIST_ID) IF_ELSE(DEFINED(THIS))(AI_ERR_NO_THIS)((AI_SetReturnAiList, CharArrayFrom16(THIS), AI_SetChrAiList, CHR_SELF, CharArrayFrom16(AI_LIST_ID))),
