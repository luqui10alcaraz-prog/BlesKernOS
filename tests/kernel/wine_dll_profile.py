#!/usr/bin/env python3
"""Read pager ownership in a paused test VM, counting shared frames once."""
import argparse,json,mmap,re,socket,struct,subprocess,tempfile
from collections import Counter, defaultdict
from functools import cache
from hashlib import sha256
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]


@cache
def load_layout(out, kernel):
    pager=(ROOT/'kernel/mm/pager.c').read_text()
    vfs=(ROOT/'kernel/drivers/core/vfs.c').read_text()
    paging=(ROOT/'kernel/mm/paging.c').read_text()
    allocator=(ROOT/'kernel/mm/memory.c').read_text()
    ata=(ROOT/'kernel/drivers/storage/ata.c').read_text()
    syscall=(ROOT/'kernel/api/syscall.c').read_text()
    ipc=(ROOT/'kernel/linux/i386_ipc.inc').read_text()
    definitions=pager[pager.index('typedef struct file_chunk'):pager.index('static pager_region_t *regions;')]
    definitions+=vfs[vfs.index('typedef enum {'):vfs.index('static vfs_page_reference_t *g_page_references;')]
    start=paging.index('typedef struct {\n    uint32_t process_id;')
    end=paging.index('} paging_process_space_t;',start)+len('} paging_process_space_t;')
    definitions+=re.search(r'^#define PAGING_PRIVATE_TABLE_MAX .*$',paging,re.M)[0]+'\n'+paging[start:end]+'\n'
    start=syscall.index('typedef struct {\n    uint32_t backing;')
    end=syscall.index('} syscall_resources_t;',start)+len('} syscall_resources_t;')
    definitions+=re.search(r'^#define SYSCALL_FD_SLOTS .*$',syscall,re.M)[0]+'\n'+syscall[start:end]+'\n'
    definitions+=ipc[ipc.index('#define BLES_GFX_MAX_SURFACES'):ipc.index('static linux_device linux_devices')]
    reserved_definitions = re.findall(r'^#define MM_(?:LINUX_EXEC|WIN32_IMAGE)_RESERVE_(?:START|END)\b.*$',allocator,re.M)
    definitions+='\n'+'\n'.join(reserved_definitions)
    end=ata.index('} ata_dma_channel_t;')+len('} ata_dma_channel_t;')
    definitions+='\n'+ata[ata.rindex('typedef struct {',0,end):end]
    keys=['region_size','region_next','pid','count','file','pages','page_size','frame','slot','source_frame','alive','source_ref','source_chunks','chunk_size','chunk_next','chunk_frames','reference_path','vfs_size','vfs_used','vfs_path','vfs_dirty','vfs_capacity','vfs_cache_size']
    expressions=['sizeof(pager_region_t)','O(pager_region_t,next)','O(pager_region_t,pid)','O(pager_region_t,count)','O(pager_region_t,file)','O(pager_region_t,pages)','sizeof(pager_page_t)','O(pager_page_t,frame)','O(pager_page_t,slot)','O(pager_page_t,source_frame)','O(pager_page_t,alive)','O(file_source_t,reference)','O(file_source_t,chunks)','sizeof(file_chunk_t)','O(file_chunk_t,next)','O(file_chunk_t,frames)','O(struct vfs_page_reference,file)+O(vfs_file_t,path)','sizeof(vfs_file_t)','O(vfs_file_t,used)','O(vfs_file_t,path)','O(vfs_file_t,cache_dirty)','O(vfs_file_t,cache_capacity)','O(vfs_file_t,cache_size)']
    source=out/'dll-offsets.c'
    keys += ['region_metadata','source_size','source_next','map_size','map_backing','map_length','map_refs','space_size','space_pid','space_directory','space_tables','space_table_count','space_borrowed_from','space_retiring']
    expressions += ['O(pager_region_t,metadata_pages)','sizeof(file_source_t)','O(file_source_t,next)','sizeof(vfs_shared_mapping_t)','O(vfs_shared_mapping_t,backing)','O(vfs_shared_mapping_t,length)','O(vfs_shared_mapping_t,references)','sizeof(paging_process_space_t)','O(paging_process_space_t,process_id)','O(paging_process_space_t,directory)','O(paging_process_space_t,table)','O(paging_process_space_t,table_count)','O(paging_process_space_t,borrowed_from)','O(paging_process_space_t,retiring)']
    keys += ['source_clean_loads','source_clean_evictions']
    expressions += ['O(file_source_t,clean_loads)','O(file_source_t,clean_evictions)']
    keys += ['resource_size','resource_pid','resource_maps','resource_map_capacity','vma_size',
             'vma_backing','vma_length','vma_shared','vma_address','vma_protection',
             'brk_base','brk_current','brk_capacity']
    expressions += ['sizeof(syscall_resources_t)','O(syscall_resources_t,process_id)',
                    'O(syscall_resources_t,vm)+O(syscall_vm_state_t,maps)',
                    'O(syscall_resources_t,vm)+O(syscall_vm_state_t,map_capacity)',
                    'sizeof(syscall_vm_map_t)','O(syscall_vm_map_t,backing)',
                    'O(syscall_vm_map_t,length)','O(syscall_vm_map_t,shared)',
                    'O(syscall_vm_map_t,address)','O(syscall_vm_map_t,protection)',
                    'O(syscall_resources_t,vm)+O(syscall_vm_state_t,brk_base)',
                    'O(syscall_resources_t,vm)+O(syscall_vm_state_t,brk_current)',
                    'O(syscall_resources_t,vm)+O(syscall_vm_state_t,brk_capacity)']
    keys += ['task_size','task_pid','task_process_id','task_state','task_zombie','task_released','task_slots',
             'task_stack_allocation','task_user_stack_allocation','task_stack_size','task_user_stack_size']
    expressions += ['sizeof(task_t)','O(task_t,pid)','O(task_t,process_id)','O(task_t,state)',
                    'TASK_ZOMBIE','O(task_t,resources_released)','TASK_MAX',
                    'O(task_t,stack_allocation)','O(task_t,user_stack_allocation)',
                    'O(task_t,stack_size)','O(task_t,user_stack_size)']
    keys += ['region_address','region_offset','task_name','task_name_size','space_indices',
             'heap_size','heap_magic','heap_bytes','heap_free','heap_owner','heap_tag','heap_next']
    expressions += ['O(pager_region_t,address)','O(pager_region_t,file_offset)','O(task_t,name)',
                    'sizeof(((task_t *)0)->name)','O(paging_process_space_t,pde_index)',
                    'sizeof(heap_block_t)','HEAP_MAGIC','O(heap_block_t,size)','O(heap_block_t,free)',
                    'O(heap_block_t,owner_process_id)','O(heap_block_t,subsystem)','O(heap_block_t,next)']
    keys += ['desktop_size','desktop_windows','desktop_programs','desktop_pixels','window_size',
             'window_next','window_content','window_stream','window_owner','program_size','program_next',
             'program_cache','program_staging','program_pid','device_size','device_refs','device_gfx',
             'gfx_context_size','gfx_pixels','gfx_scratch']
    expressions += ['sizeof(gui_desktop_t)','O(gui_desktop_t,first_window)','O(gui_desktop_t,first_program)',
                    'O(gui_desktop_t,surface)+O(gui_surface_t,pixels)','sizeof(gui_window_t)',
                    'O(gui_window_t,next)','O(gui_window_t,content_cache)','O(gui_window_t,stream_pixels)',
                    'O(gui_window_t,owner_pid)','sizeof(gui_program_t)','O(gui_program_t,next)',
                    'O(gui_program_t,paint_cache)+O(gui_surface_t,pixels)',
                    'O(gui_program_t,paint_staging)+O(gui_surface_t,pixels)','O(gui_program_t,callback_pid)',
                    'sizeof(linux_device)','O(linux_device,refs)','O(linux_device,gfx)',
                    'sizeof(bles_gfx_context)','O(bles_gfx_context,pixels)','O(bles_gfx_context,scratch)']
    keys.extend(('linux_exec_reserve_start','linux_exec_reserve_end','win32_image_reserve_start','win32_image_reserve_end'))
    expressions.extend('MM_'+key.upper() for key in keys[-4:])
    keys.extend(('ata_dma_size','ata_dma_allocation','ata_dma_pages'))
    expressions.extend(('sizeof(ata_dma_channel_t)','O(ata_dma_channel_t,allocation)',
                        re.search(r'mm_vm_frame_alloc\((\d+)U,&dma->allocation\)',ata)[1]))
    headers = ['kernel/include/pager.h', 'kernel/include/vfs.h', 'kernel/include/iso9660.h',
               'kernel/include/network.h', 'kernel/include/task.h', 'kernel/include/memory.h', 'gui/gui.h']
    fbdev = 'ports/tinyx/upstream/tinycorelinux-tinyx/kdrive/fbdev/'
    headers.extend((fbdev + 'blesgfx.h', fbdev + 'blesvirgl.h'))
    includes = ''.join(f'#include "{header}"\n' for header in headers)
    source.write_text(includes+definitions+'\nextern int printf(const char *,...);\n#define O(t,m) ((unsigned)__builtin_offsetof(t,m))\nint main(void){printf("'+' '.join(['%u']*len(keys))+'",'+','.join(expressions)+');}\n')
    subprocess.run(['gcc','-m32','-I'+str(ROOT),str(source),'-o',str(out/'dll-offsets')],check=True)
    layout=dict(zip(keys,map(int,subprocess.check_output([str(out/'dll-offsets')],text=True).split())))
    symbols=subprocess.check_output(['nm','-S',str(kernel)],text=True)
    def symbol(name):
        match=re.search(r'^([0-9a-f]+) ([0-9a-f]+) [bBdD] '+re.escape(name)+r'$',symbols,re.M)
        if not match:raise ValueError('missing diagnostic symbol '+name)
        return int(match[1],16),int(match[2],16)
    return layout, symbol


def capture(out, name, ram, kernel, cmd, *, inspect_contents=False, inspect_zero=False):
    layout, symbol = load_layout(out,kernel)
    base = symbol('regions')[0]
    rejected = []
    with tempfile.TemporaryDirectory(prefix='bk-wine-frames-') as temporary:
        scratch=Path(temporary)/'guest-ram.bin'
        for attempt in range(3):
            cmd('stop')
            try:
                cmd('pmemsave',{'val':0,'size':ram*1048576,'filename':str(scratch)})
            finally:
                cmd('cont')
            try:
                with scratch.open('rb') as stream, mmap.mmap(stream.fileno(),0,access=mmap.ACCESS_READ) as snapshot:
                    result = read_owners(ram,snapshot,layout,symbol,base,inspect_contents=inspect_contents,inspect_zero=inspect_zero)
                if result['vm_pool_bitmap_frames_used'] != result['vm_pool_frames_used']:
                    raise ValueError('VM bitmap was captured between allocator updates')
            except (ValueError, AssertionError, struct.error) as error:
                if attempt == 2:
                    raise
                rejected.append(f'{type(error).__name__}: {error}')
            else:
                result['rejected_snapshots'] = rejected
                (out/(name+'.json')).write_text(json.dumps(result,indent=2))
                print(json.dumps({k:result[k] for k in ('owner_frames','unattributed_vm_frames')}))
                return result


def read_owners(ram,snapshot,layout,symbol,base,*,inspect_contents=False,inspect_zero=False):
    def memory(address,size):
        assert 0<address<ram*1048576 and size<=ram*1048576-address
        return snapshot[address:address+size]
    def word(data,offset=0):return struct.unpack_from('<I',data,offset)[0]
    rows={};sources={};private=set();clean=set();seen=set();handles=[]
    zero_anon_frames=set()
    owners={name:set() for name in ('pager_metadata','pager_clean_cache','idle_vfs_cache',
                                    'active_vfs_cache','vfs_shared_maps','process_page_tables',
                                    'vma_metadata','eager_vma_backing','ata_dma','kernel_page_tables')}
    spaces=[]
    views={}
    region_metadata=set()
    region_slab_frames=set()
    region_metadata_bytes=0
    reserved_pager_slots=0
    file_metadata=set()
    file_chunks=0
    file_sources=0
    file_activity=[]
    try:
        clean_eviction_counter=symbol('g_mem_audit_clean_file_evictions')[0]
    except ValueError:
        clean_eviction_counter=None
    files,files_size=symbol('g_files')
    vfs_slots=int(re.search(r'^#define VFS_MAX_OPEN_FILES\s+(\d+)',(ROOT/'kernel/include/vfs.h').read_text(),re.M)[1])
    vfs_layout_matches=(files_size==vfs_slots*layout['vfs_size'])
    if vfs_layout_matches:
        rawfiles=memory(files,files_size)
        for index in range(vfs_slots):
            raw=rawfiles[index*layout['vfs_size']:(index+1)*layout['vfs_size']]
            if raw[layout['vfs_used']]:handles.append({'fd':index,'path':raw[layout['vfs_path']:layout['vfs_path']+260].split(b'\0')[0].decode(errors='replace'),'dirty':bool(raw[layout['vfs_dirty']]),'capacity':word(raw,layout['vfs_capacity']),'size':word(raw,layout['vfs_cache_size'])})
    pointer=word(memory(base,4))
    while pointer:
        assert pointer not in seen and len(seen)<10000;seen.add(pointer)
        header=memory(pointer,layout['region_size']);pid=word(header,layout['pid']);count=word(header,layout['count']);file=word(header,layout['file'])
        region_metadata_bytes += layout['pages'] + count*layout['page_size']
        reserved_pager_slots += count
        metadata_pages=word(header,layout['region_metadata'])
        if metadata_pages:
            if pointer&4095:
                raise ValueError('unaligned contiguous pager region')
            region_metadata.update(range(pointer,pointer+4096*metadata_pages,4096))
        else:
            if not pointer&4095:
                raise ValueError('pager region in a slab overlaps its frame header')
            frame=pointer&~4095
            region_metadata.add(frame)
            region_slab_frames.add(frame)
        path='[anonymous]'
        if file:
            if file not in sources:
                source=memory(file,max(layout['source_ref'],layout['source_chunks'])+4)
                if vfs_layout_matches:
                    ref=word(source,layout['source_ref']);path=memory(ref+layout['reference_path'],260).split(b'\0')[0].decode(errors='replace')
                else:
                    path=f'[source {file:#x}]'
                sources[file]=path
            path=sources[file]
        key=(pid,path);row=rows.setdefault(key,{'pid':pid,'path':path,'regions':0,'reserved_pages':0,'private_pages':0,'source_mappings':0,'swapped_pages':0})
        row['regions']+=1;body=memory(pointer+layout['pages'],count*layout['page_size'])
        for i in range(count):
            raw=body[i*layout['page_size']:(i+1)*layout['page_size']]
            if not raw[layout['alive']]:continue
            row['reserved_pages']+=1;frame=word(raw,layout['frame']);borrow=word(raw,layout['source_frame'])
            if frame:
                private.add(frame);row['private_pages']+=1
                if inspect_zero and not file and not borrow and memory(frame,4096).count(0)==4096:
                    zero_anon_frames.add(frame)
                    row['zero_anon_private_pages']=row.get('zero_anon_private_pages',0)+1
            if borrow:clean.add(borrow);row['source_mappings']+=1
            if word(raw,layout['slot']):row['swapped_pages']+=1
            if frame or borrow:
                va=word(header,layout['region_address'])+4096*i
                offset=word(header,layout['region_offset'])+4096*i if file else None
                views.setdefault(pid,{})[va]=(path,offset,frame or borrow,bool(frame))
        pointer=word(header,layout['region_next'])
    pointer=word(memory(symbol('file_sources')[0],4))
    seen.clear()
    while pointer:
        assert pointer not in seen and len(seen)<10000;seen.add(pointer)
        source_size=layout['source_size'] if clean_eviction_counter else max(
            layout['source_chunks'],layout['source_next'])+4
        source=memory(pointer,source_size)
        if clean_eviction_counter:
            loads=word(source,layout['source_clean_loads'])
            evictions=word(source,layout['source_clean_evictions'])
            if loads or evictions:
                file_activity.append({'path':sources.get(pointer,f'[source {pointer:#x}]'),
                                      'clean_loads':loads,'pressure_evictions':evictions})
        file_sources+=1
        file_metadata.add(pointer & ~4095)
        chunk=word(source,layout['source_chunks'])
        chunks=set()
        while chunk:
            assert chunk not in chunks and len(chunks)<16384;chunks.add(chunk)
            raw=memory(chunk,layout['chunk_size'])
            file_chunks+=1
            file_metadata.add(chunk & ~4095)
            owners['pager_clean_cache'].update(frame for frame in struct.unpack_from('<64I',raw,layout['chunk_frames']) if frame)
            chunk=word(raw,layout['chunk_next'])
        pointer=word(source,layout['source_next'])
    try:
        signal_slabs=symbol('g_linux_signal_slabs')[0]
    except ValueError:
        pass  # Older kernels keep the signal objects in the heap.
    else:
        owners['linux_signal_state']=set()
        pointer=word(memory(signal_slabs,4))
        while pointer:
            if pointer&4095 or pointer in owners['linux_signal_state']:
                raise ValueError('invalid Linux signal slab list')
            owners['linux_signal_state'].add(pointer)
            pointer=word(memory(pointer,4))
    for table in ('g_private_maps','g_shared_maps'):
        address,size=symbol(table)
        assert size%layout['map_size']==0
        raw=memory(address,size)
        for i in range(0,size,layout['map_size']):
            backing=word(raw,i+layout['map_backing'])
            if not backing:continue
            length=word(raw,i+layout['map_length'])
            refs=word(raw,i+layout['map_refs'])
            owner='vfs_shared_maps' if table=='g_shared_maps' else ('active_vfs_cache' if refs else 'idle_vfs_cache')
            owners[owner].update(range(backing, backing+length, 4096))
    address,size=symbol('g_process_spaces')
    assert size%layout['space_size']==0
    raw=memory(address,size)
    translations={}
    borrowers = {}
    retiring = set()
    for i in range(0,size,layout['space_size']):
        pid=word(raw,i+layout['space_pid'])
        if not pid:continue
        directory=word(raw,i+layout['space_directory'])
        borrowed_from=word(raw,i+layout['space_borrowed_from'])
        if borrowed_from:borrowers[pid] = borrowed_from
        if raw[i+layout['space_retiring']]:retiring.add(pid)
        count=struct.unpack_from('<H',raw,i+layout['space_table_count'])[0]
        assert count<=(layout['space_size']-layout['space_tables'])//4
        owners['process_page_tables'].update(frame for frame in
            (directory,*struct.unpack_from(f'<{count}I',raw,i+layout['space_tables'])) if frame)
        spaces.append({'pid':pid,'tables':count,'directory':bool(directory),
                       'borrowed_from':borrowed_from})
        ptes=translations.setdefault(pid,{})
        for j in range(count):
            table=word(raw,i+layout['space_tables']+4*j)
            index=struct.unpack_from('<H',raw,i+layout['space_indices']+2*j)[0]
            for slot,entry in enumerate(struct.unpack('<1024I',memory(table,4096))):
                # Supervisor identity entries also live in private tables.
                if entry & 5 == 5:
                    ptes[(index<<22)|(slot<<12)]=entry
    for pid in borrowers:
        owner = pid
        visited = set()
        while owner in borrowers and owner not in retiring and owner not in visited:
            visited.add(owner)
            owner = borrowers[owner]
        if owner in translations and owner not in retiring and owner not in visited:
            translations[pid] = translations[owner]
            views[pid] = views.get(owner,{})
    address,size=symbol('resources')
    assert size%layout['resource_size']==0
    raw=memory(address,size)
    virtual_memory = {}
    for i in range(0,size,layout['resource_size']):
        pid = word(raw,i+layout['resource_pid'])
        if not pid:continue
        maps=word(raw,i+layout['resource_maps'])
        capacity=word(raw,i+layout['resource_map_capacity']) if maps else 0
        byte_count=capacity*layout['vma_size']
        owners['vma_metadata'].update(range(maps,maps+byte_count,4096))
        vmas=memory(maps,byte_count) if byte_count else b''
        reserved, committed = [], []
        brk_base = word(raw,i+layout['brk_base'])
        brk_current = word(raw,i+layout['brk_current'])
        brk_capacity = word(raw,i+layout['brk_capacity'])
        if brk_capacity:
            reserved.append((brk_base,brk_base+brk_capacity))
        if brk_current > brk_base:
            committed.append((brk_base,brk_current))
        for j in range(0,byte_count,layout['vma_size']):
            start = word(vmas,j+layout['vma_address'])
            length = word(vmas,j+layout['vma_length'])
            if start and length:
                va_range = (start,start+length)
                reserved.append(va_range)
                if word(vmas,j+layout['vma_protection']):
                    committed.append(va_range)
            backing=word(vmas,j+layout['vma_backing'])
            if backing and not word(vmas,j+layout['vma_shared']):
                owners['eager_vma_backing'].update(range(backing,backing+length,4096))
        virtual_memory[pid] = {'linux_vma_reserved_bytes':interval_bytes(reserved),
                               'linux_vma_committed_bytes':interval_bytes(committed)}
    reserved=word(memory(symbol('g_vm_frame_reserved_pages')[0],4))
    used=word(memory(symbol('g_vm_frame_used')[0],4))-reserved
    pool_start=word(memory(symbol('g_vm_frame_start')[0],4))
    pool_pages=word(memory(symbol('g_vm_frame_pages')[0],4))
    bitmap=memory(symbol('g_vm_frame_bitmap')[0],((pool_pages+31)//32)*4)
    owners['pager_metadata']=region_metadata | file_metadata
    owners['pager_private']=private
    ata_dma,size=symbol('g_ata_dma')
    stride=layout['ata_dma_size']
    if size%stride:
        raise ValueError('ATA DMA layout does not match loaded kernel')
    channels=memory(ata_dma,size)
    for offset in range(0,size,stride):
        address=word(channels,offset+layout['ata_dma_allocation'])
        if address:
            owners['ata_dma'].update(range(address,address+4096*layout['ata_dma_pages'],4096))
    split,size=symbol('split_dynamic_tables')
    owners['kernel_page_tables'].update(frame for (frame,) in struct.iter_unpack('<I',memory(split,size)) if frame)
    bitmap_used=sum(byte.bit_count() for byte in bitmap)-reserved
    windows = [(layout[k+'_reserve_start'],layout[k+'_reserve_end']) for k in ('linux_exec','win32_image')]
    pool_end = pool_start + pool_pages*4096
    expected_reserved = sum(max(0,min(end,pool_end)-max(start,pool_start))//4096 for start,end in windows)
    if expected_reserved != reserved:
        raise ValueError('VM pool reserved windows disagree with loaded kernel')
    def pool_has(frame):
        index=(frame-pool_start)//4096
        return (frame%4096==0 and 0<=index<pool_pages and
                not any(start<=frame<end for start,end in windows) and
                bool(bitmap[index//8] & (1<<(index%8))))
    outside={k:sum(not pool_has(frame) for frame in frames) for k,frames in owners.items()}
    owners={k:{frame for frame in frames if pool_has(frame)} for k,frames in owners.items()}
    accounted=set().union(*owners.values())
    tasks_address,tasks_size=symbol('tasks')
    task_layout_matches=tasks_size==layout['task_size']*layout['task_slots']
    zombies=[]
    task_labels={}
    if task_layout_matches:
        for offset in range(0,tasks_size,layout['task_size']):
            task=memory(tasks_address+offset,layout['task_size'])
            tid=word(task,layout['task_pid'])
            if tid:
                pid=word(task,layout['task_process_id'])
                start=layout['task_name']
                label=task[start:start+layout['task_name_size']].split(b'\0')[0].decode(errors='replace')
                task_labels.setdefault(pid,[]).append({
                    'tid':tid,'name':label,
                    'kernel_stack_allocation':word(task,layout['task_stack_allocation']),
                    'user_stack_allocation':word(task,layout['task_user_stack_allocation']),
                    'kernel_stack_usable_bytes':word(task,layout['task_stack_size']),
                    'user_stack_usable_bytes':word(task,layout['task_user_stack_size']),
                })
            if word(task,layout['task_state'])==layout['task_zombie']:
                zombies.append({'pid':word(task,layout['task_pid']),
                                'process_id':word(task,layout['task_process_id']),
                                'resources_released':bool(task[layout['task_released']])})
    if region_metadata_bytes > 4096*len(region_metadata):
        raise ValueError('pager region metadata exceeds its backing frames')
    result={'method':'paused VM; unique physical frames by owner; mapped_source_frames is a view and may overlap owner categories','layout':layout,'handles':handles,'private_frames':len(private),'mapped_source_frames':len(clean),'rows':sorted(rows.values(),key=lambda r:(-r['private_pages'],r['pid'],r['path'])),
        'vm_pool_frames_used':used,'vm_pool_bitmap_frames_used':bitmap_used,
        'owner_frames':{k:len(v) for k,v in owners.items()},
            'identified_vm_frames':len(accounted),'unattributed_vm_frames':used-len(accounted),
        'outside_allocated_vm_pool':outside,'process_spaces':spaces,
        'pager_metadata_detail':{'region_frames':len(region_metadata),'file_frames':len(file_metadata),
                                 'region_slab_frames':len(region_slab_frames),
                                 'file_sources':file_sources,'file_chunks':file_chunks,
                                 'region_struct_bytes':region_metadata_bytes,
                                 'region_frame_padding_bytes':4096*len(region_metadata)-region_metadata_bytes,
                                 'unused_page_slots':reserved_pager_slots-sum(row['reserved_pages'] for row in rows.values())},
        'vfs_handle_layout_matches':vfs_layout_matches,
        'task_layout_matches':task_layout_matches,'zombie_tasks':zombies}
    counter_names = ('vm_peak_pages','cow_copies','file_first_write','clean_file_loads',
                     'swap_ins','fork_private_copies','fork_swap_ins','fork_borrowed')
    try:
        symbol('g_mem_audit_vm_peak_pages')
    except ValueError:
        pass  # Standard kernel has no diagnostic counters.
    else:
        result['kernel_audit_since_boot'] = {
            key: word(memory(symbol('g_mem_audit_'+key)[0],4)) for key in counter_names
        }
    if inspect_zero:
        result['zero_anon_private_frames'] = len(zero_anon_frames)
        result['zero_anon_scope'] = 'resident private anonymous pages at snapshot; not necessarily fork copies'
    if clean_eviction_counter:
        result['kernel_audit_since_boot']['clean_file_evictions'] = word(memory(clean_eviction_counter,4))
        result['resident_file_source_activity'] = sorted(
            file_activity,key=lambda row:(-row['pressure_evictions'],-row['clean_loads'],row['path']))
    result.update(physical_breakdown(memory,word,symbol,layout,pool_has,translations,views,
                                     task_labels,owners,used,inspect_contents or 'kernel_audit_since_boot' in result))
    reserved_by_pid, swapped_by_pid = Counter(), Counter()
    for row in rows.values():
        reserved_by_pid[row['pid']] += row['reserved_pages']
        swapped_by_pid[row['pid']] += row['swapped_pages']
    for process in result['processes']:
        pid = process['pid']
        process.update(virtual_memory.get(pid,{}))
        process['pager_reserved_pages'] = reserved_by_pid[pid]
        process['pager_swapped_pages'] = swapped_by_pid[pid]
    return result


def interval_bytes(intervals):
    """Match the kernel's union of Linux VMA ranges and the program break."""
    end = total = 0
    for start, stop in sorted(intervals):
        total += max(0,stop-max(start,end))
        end = max(stop,end)
    return total


def physical_breakdown(memory, word, symbol, layout, pool_has, translations, views,
                       task_labels, owners, pool_used, inspect_contents):
    page_size = 4096
    heap_start = word(memory(symbol('heap_start_address')[0],4))
    heap_end = word(memory(symbol('heap_end_address')[0],4))
    pointer = word(memory(symbol('heap_head')[0],4))
    reservation = word(memory(symbol('heap_exec_reservation')[0],4))
    header_size = layout['heap_size']
    tags = ('other','gui','vfs','vm','process','audio','network','driver')
    heap_pages = defaultdict(set)
    heap_payload = Counter()
    process_heap = Counter()
    allocated_blocks = {}
    header_bytes = free_bytes = largest_free = headers = 0
    while pointer:
        if not heap_start <= pointer <= heap_end-header_size:
            raise ValueError(f'heap header outside allocator: {pointer:#x}')
        header = memory(pointer,header_size)
        if word(header) != layout['heap_magic']:
            raise ValueError(f'heap magic mismatch at {pointer:#x}')
        payload = word(header,layout['heap_bytes'])
        next_block = word(header,layout['heap_next'])
        end = pointer + header_size + payload
        if end > heap_end or (next_block and next_block != end):
            raise ValueError(f'invalid heap extent at {pointer:#x}')
        headers += 1
        header_bytes += header_size
        for frame in range(pointer & ~4095,(pointer+header_size+4095)&~4095,page_size):
            heap_pages[frame].add('headers')
        if header[layout['heap_free']]:
            free_bytes += payload
            largest_free = max(largest_free,payload)
        elif pointer != reservation and payload:
            tag = header[layout['heap_tag']]
            subsystem = tags[tag] if tag < len(tags) else f'unknown-{tag}'
            heap_payload[subsystem] += payload
            process_heap[word(header,layout['heap_owner'])] += payload
            allocated_blocks[pointer+header_size] = payload
            for frame in range((pointer+header_size)&~4095,(end+4095)&~4095,page_size):
                heap_pages[frame].add(subsystem)
        pointer = next_block

    consumers = defaultdict(set)
    processes = {}
    modules = defaultdict(lambda: {'frames':set(),'private':set(),'dirty':set(),'file_offsets':set(),'pids':set()})
    offsets = defaultdict(lambda: defaultdict(set))
    disagreements = 0
    for pid, ptes in translations.items():
        frames = set()
        backing = Counter()
        for va, pte in ptes.items():
            frame = pte & ~4095
            if not pool_has(frame) and frame not in heap_pages:
                backing['outside_managed_allocators'] += 1
                continue
            frames.add(frame)
            consumers[frame].add(pid)
            view = views.get(pid,{}).get(va)
            if view is None:
                backing['without_pager_path'] += 1
                continue
            path,offset,expected,private = view
            if expected != frame:
                disagreements += 1
                continue
            if offset is None:
                backing['anonymous_pager'] += 1
                continue
            backing['file_private' if private else 'file_cached'] += 1
            module = modules[path]
            module['frames'].add(frame)
            module['file_offsets'].add(offset)
            module['pids'].add(pid)
            if inspect_contents:
                offsets[path][offset].add(frame)
            if private:
                module['private'].add(frame)
                if pte & 0x40:
                    module['dirty'].add(frame)
        processes[pid] = (frames,backing)

    rows = []
    stack_blocks = set()
    for pid in sorted(set(processes)|set(task_labels)| (set(process_heap)-{0})):
        frames, backing = processes.get(pid,(set(),{}))
        task_stacks = defaultdict(set)
        for task in task_labels.get(pid,[]):
            for role in ('kernel','user'):
                pointer = task[role+'_stack_allocation']
                if pointer in allocated_blocks:
                    task_stacks[role].add(pointer)
                    stack_blocks.add(pointer)
        rows.append({'pid':pid,'tasks':task_labels.get(pid,[]),
                     'mapped_unique_bytes':len(frames)*page_size,
                     'exclusive_mapping_bytes':sum(len(consumers[f])==1 for f in frames)*page_size,
                     'shared_mapping_bytes':sum(len(consumers[f])>1 for f in frames)*page_size,
                     'proportional_mapping_bytes':round(sum(page_size/len(consumers[f]) for f in frames)),
                     'owned_heap_payload_bytes':process_heap[pid],
                     'stack_heap_payload_bytes':{role:sum(allocated_blocks[p] for p in task_stacks[role])
                                                 for role in ('kernel','user')},
                     'resident_virtual_pages_by_backing':dict(backing)})
    # A PTE is a view. Merge the views with allocator owners before charging
    # a frame, and keep mixed owners visible instead of relying on priority.
    pool_tags = defaultdict(set)
    for owner, frames in owners.items():
        for frame in frames:
            pool_tags[frame].add(owner)
    for frame in consumers:
        if pool_has(frame) and frame not in pool_tags:
            pool_tags[frame].add('user_translation_only')
    partition = lambda groups: dict(Counter('+'.join(sorted(v)) for v in groups.values()))
    file_details = []
    for path,m in modules.items():
        detail = dict(path=path,resident_bytes=len(m['frames'])*page_size,
                      private_resident_bytes=len(m['private'])*page_size,
                      private_pte_dirty_bytes=len(m['dirty'])*page_size,
                      unique_file_offsets=len(m['file_offsets']),pids=sorted(m['pids']))
        if inspect_contents:
            identical_extras = 0
            dirty_offsets = []
            for offset, frames in sorted(offsets[path].items()):
                if frames & m['dirty']:
                    dirty_offsets.append(offset)
                if len(frames) > 1:
                    contents = {sha256(memory(frame,page_size)).digest() for frame in frames}
                    identical_extras += len(frames)-len(contents)
            detail['same_file_offset_identical_extra_bytes'] = identical_extras*page_size
            detail['private_dirty_file_offsets'] = dirty_offsets
        file_details.append(detail)
    installed = word(memory(symbol('system_total_bytes')[0],4))
    fixed_reservation = word(memory(symbol('system_reserved_bytes')[0],4))
    allocated_bytes = header_bytes+sum(heap_payload.values())+pool_used*page_size
    if not 0 <= allocated_bytes <= installed-fixed_reservation:
        raise ValueError('allocator usage exceeds addressable memory')
    bfs4 = {}
    for name, field in (('g_cache','cache'),('g_read_ahead','read_ahead')):
        try:
            address = word(memory(symbol(name)[0],4))
        except ValueError:
            continue
        bfs4[field+'_heap_bytes'] = allocated_blocks.get(address) if address else 0
    return {
        'allocator':{'heap_headers':headers,'heap_header_bytes':header_bytes,
                     'heap_payload_bytes':dict(heap_payload),'heap_free_bytes':free_bytes,
                     'largest_free_heap_block_bytes':largest_free,
                     'external_heap_fragmentation_ratio':1-largest_free/free_bytes if free_bytes else None,
                     'heap_physical_pages_by_owner':partition(heap_pages),
                     'heap_unique_pages':len(heap_pages),
                     'pool_physical_pages_by_owner':partition(pool_tags),
                     'unattributed_pool_pages':pool_used-len(pool_tags),
                     'global_used_bytes_reconstructed':allocated_bytes,
                     'installed_ram_bytes':installed,
                     'outside_allocator_capacity_bytes':fixed_reservation,
                     'managed_free_bytes_reconstructed':installed-fixed_reservation-allocated_bytes,
                     'managed_unique_physical_pages':len(heap_pages)+pool_used},
        'processes':sorted(rows,key=lambda row:-row['proportional_mapping_bytes']),
        'file_mappings':sorted(file_details,key=lambda row:-row['resident_bytes']),
        'unique_managed_user_mapped_pages':len(consumers),
        'shared_user_mapped_pages':sum(len(pids)>1 for pids in consumers.values()),
        'pager_translation_disagreements':disagreements,
        'known_task_stack_heap_payload_bytes':sum(allocated_blocks[p] for p in stack_blocks),
        'bfs4_buffers':bfs4,
        'graphics_buffers':graphics_buffers(memory,word,symbol,layout,allocated_blocks) if inspect_contents else None,
    }


def graphics_buffers(memory, word, symbol, layout, allocations):
    """Account for known graphics pointers as a view of the heap ledger."""
    by_address = {}
    def add(pointer, role, owner=None):
        if not pointer:
            return
        row = by_address.setdefault(pointer, {'address':pointer,'heap_payload_bytes':allocations.get(pointer),
                                              'roles':[]})
        entry = {'role':role,'pid':owner}
        if entry not in row['roles']:
            row['roles'].append(entry)

    def walk(pointer, kind):
        seen = set()
        while pointer:
            if pointer in seen or len(seen) >= 4096:
                raise ValueError(f'{kind} graphics list is cyclic or too large')
            seen.add(pointer)
            data = memory(pointer,layout[kind+'_size'])
            yield data
            pointer = word(data,layout[kind+'_next'])

    desktop_address = word(memory(symbol('g_desktop')[0],4))
    if desktop_address:
        desktop = memory(desktop_address,layout['desktop_size'])
        add(word(desktop,layout['desktop_pixels']),'desktop_pixels')
        for window in walk(word(desktop,layout['desktop_windows']),'window'):
            pid = word(window,layout['window_owner'])
            add(word(window,layout['window_content']),'window_content_cache',pid)
            add(word(window,layout['window_stream']),'window_stream_pixels',pid)
        for program in walk(word(desktop,layout['desktop_programs']),'program'):
            pid = word(program,layout['program_pid'])
            add(word(program,layout['program_cache']),'desktop_program_paint_cache',pid)
            add(word(program,layout['program_staging']),'desktop_program_paint_staging',pid)

    device_address, size = symbol('linux_devices')
    stride = layout['device_size']
    if size != 128*stride:
        raise ValueError('Linux graphics device layout does not match loaded kernel')
    devices = memory(device_address,size)
    for offset in range(0,size,stride):
        context = word(devices,offset+layout['device_gfx'])
        if context and word(devices,offset+layout['device_refs']):
            gfx = memory(context,layout['gfx_context_size'])
            add(word(gfx,layout['gfx_pixels']),'blesgfx_pixels')
            add(word(gfx,layout['gfx_scratch']),'blesgfx_scratch')
    return {'known_heap_payload_bytes':sum(row['heap_payload_bytes'] or 0 for row in by_address.values()),
            'buffers':sorted(by_address.values(),key=lambda row:-(row['heap_payload_bytes'] or 0))}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--name', default='dll-profile')
    p.add_argument('--sock', help='QMP socket of an isolated GUI test with loaded-kernel.elf')
    p.add_argument('--ram', type=int, help='guest RAM in MiB when using --sock')
    a = p.parse_args()
    out = a.out.resolve()
    if a.sock:
        if not a.ram or a.ram < 1:
            p.error('--sock requires --ram')
        endpoint, ram, kernel = a.sock, a.ram, out/'loaded-kernel.elf'
    else:
        vm = json.loads((out/'vm.json').read_text())
        endpoint, ram, kernel = vm['sock'], vm['ram'], out/'kernel.elf'
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(30)
        sock.connect(endpoint)
        with sock.makefile('rwb', buffering=0) as stream:
            stream.readline()

            def cmd(name, arguments=None):
                stream.write((json.dumps({'execute': name, 'arguments': arguments or {}})+'\n').encode())
                while True:
                    response = json.loads(stream.readline())
                    if 'error' in response:
                        raise RuntimeError(response)
                    if 'return' in response:
                        return response['return']

            cmd('qmp_capabilities')
            capture(out, a.name, ram, kernel, cmd)


if __name__ == '__main__':
    main()
